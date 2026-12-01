#include "xmos_wake.h"

#include <cmath>
#include <cstring>

#include "esp_rom_crc.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "nvs.h"
#include "tensorflow/lite/schema/schema_generated.h"

namespace esphome::xmos_wake {
static constexpr size_t LIMIT = 65536;
static constexpr auto TAG = "xmos_wake";
static uint32_t crc32_model(const uint8_t* p, size_t n) {
  return esp_rom_crc32_le(0, p, n);
}
static uint32_t u32(const uint8_t* p) {
  return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 |
         uint32_t(p[3]) << 24;
}
static void put32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = v >> (8 * i);
}

static bool compatible(const uint8_t* p, size_t n) {
  if (n < 12 || n > LIMIT) return false;
  flatbuffers::Verifier verifier(p, n);
  if (!tflite::VerifyModelBuffer(verifier)) return false;
  const auto* m = tflite::GetModel(p);
  if (m->version() != 3 || !m->operator_codes() || !m->subgraphs() ||
      !m->subgraphs()->size())
    return false;
  for (const auto* op : *m->operator_codes()) {
    switch (
        std::max(int(op->builtin_code()), int(op->deprecated_builtin_code()))) {
      case tflite::BuiltinOperator_CALL_ONCE:
      case tflite::BuiltinOperator_VAR_HANDLE:
      case tflite::BuiltinOperator_READ_VARIABLE:
      case tflite::BuiltinOperator_ASSIGN_VARIABLE:
      case tflite::BuiltinOperator_RESHAPE:
      case tflite::BuiltinOperator_CONCATENATION:
      case tflite::BuiltinOperator_STRIDED_SLICE:
      case tflite::BuiltinOperator_CONV_2D:
      case tflite::BuiltinOperator_DEPTHWISE_CONV_2D:
      case tflite::BuiltinOperator_SPLIT_V:
      case tflite::BuiltinOperator_FULLY_CONNECTED:
      case tflite::BuiltinOperator_LOGISTIC:
      case tflite::BuiltinOperator_QUANTIZE:
        break;
      default:
        return false;
    }
  }
  if (!m->buffers()) return false;
  for (const auto* graph : *m->subgraphs()) {
    if (!graph->tensors() || !graph->operators()) return false;
    for (const auto* tensor : *graph->tensors()) {
      if (tensor->buffer() >= m->buffers()->size()) return false;
    }
    for (const auto* op : *graph->operators()) {
      if (op->opcode_index() >= m->operator_codes()->size() || !op->inputs() ||
          !op->outputs())
        return false;
      for (auto id : *op->inputs())
        if (id != -1 && uint32_t(id) >= graph->tensors()->size()) return false;
      for (auto id : *op->outputs())
        if (uint32_t(id) >= graph->tensors()->size()) return false;
    }
  }
  auto g = m->subgraphs()->Get(0);
  if (!g->tensors() || !g->inputs() || g->inputs()->size() != 1 ||
      !g->outputs() || g->outputs()->size() != 1)
    return false;
  unsigned i = g->inputs()->Get(0), o = g->outputs()->Get(0);
  if (i >= g->tensors()->size() || o >= g->tensors()->size()) return false;
  auto in = g->tensors()->Get(i), out = g->tensors()->Get(o);
  auto s = in->shape();
  if (!s || s->size() != 3 || s->Get(0) != 1 || s->Get(1) != 3 ||
      s->Get(2) != 40 || in->type() != tflite::TensorType_INT8 ||
      out->type() != tflite::TensorType_UINT8 || !out->shape())
    return false;
  for (auto d : *out->shape())
    if (d != 1) return false;
  auto input_quant = in->quantization();
  if (!input_quant || !input_quant->scale() ||
      input_quant->scale()->size() != 1 ||
      !std::isfinite(input_quant->scale()->Get(0)) ||
      input_quant->scale()->Get(0) <= 0)
    return false;
  auto q = out->quantization();
  return q && q->scale() && q->scale()->size() == 1 &&
         q->scale()->Get(0) == 1.f / 256 && q->zero_point() &&
         q->zero_point()->size() == 1 && q->zero_point()->Get(0) == 0;
}

void BootModel::configure(voice_kit::VoiceKit* kit, const uint8_t* data,
                          size_t size, uint32_t crc, uint32_t cutoff,
                          uint32_t window, const char* label) {
  kit_ = kit;
  data_ = data;
  active_ = {uint32_t(size), crc, cutoff, window, {}};
  snprintf(active_.label, sizeof(active_.label), "%s", label);
}

void BootModel::setup() {
  nvs_handle_t h;
  if (nvs_open("xmos_wake", NVS_READONLY, &h) == ESP_OK) {
    size_t n = 0;
    if (nvs_get_blob(h, "model", nullptr, &n) == ESP_OK && n > sizeof(Meta) &&
        n <= LIMIT + sizeof(Meta)) {
      stored_ = RAMAllocator<uint8_t>().make_unique_array_for_overwrite(n);
      if (stored_ && nvs_get_blob(h, "model", stored_.get(), &n) == ESP_OK) {
        Meta m;
        memcpy(&m, stored_.get(), sizeof(m));
        const uint8_t* p = stored_.get() + sizeof(m);
        if (m.size == n - sizeof(m) && m.cutoff && m.cutoff <= 65536 &&
            m.window && m.window <= 32 && m.label[0] &&
            memchr(m.label, 0, sizeof(m.label)) &&
            crc32_model(p, m.size) == m.crc && compatible(p, m.size)) {
          active_ = m;
          data_ = p;
        } else
          ESP_LOGW(TAG, "Saved model invalid; using built-in Hey Arya");
      }
    }
    nvs_close(h);
  }
  label_ = active_.label;
}

bool BootModel::begin_upload(std::string label, int size, uint32_t crc,
                             int cutoff, int window) {
  if (label.empty() || label.size() >= sizeof(pending_.label) || size < 12 ||
      size > int(LIMIT) || cutoff < 1 || cutoff > 65536 || window < 1 ||
      window > 32)
    return false;
  auto buffer = RAMAllocator<uint8_t>().make_unique_array_for_overwrite(
      sizeof(Meta) + size);
  if (!buffer) return false;
  staging_ = std::move(buffer);
  pending_ = {uint32_t(size), crc, uint32_t(cutoff), uint32_t(window), {}};
  memcpy(pending_.label, label.data(), label.size());
  memcpy(staging_.get(), &pending_, sizeof(Meta));
  received_ = 0;
  return true;
}

static int nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}
bool BootModel::chunk(int offset, const std::string& hex) {
  if (!staging_ || offset < 0 || size_t(offset) > received_ || hex.empty() ||
      hex.size() > 2048 || hex.size() % 2 ||
      hex.size() / 2 > pending_.size - size_t(offset))
    return false;
  const size_t count = hex.size() / 2;
  if (size_t(offset) < received_ && offset + count > received_) return false;
  uint8_t* dest = staging_.get() + sizeof(Meta) + offset;
  for (size_t i = 0; i < count; ++i) {
    int a = nibble(hex[2 * i]), b = nibble(hex[2 * i + 1]);
    if (a < 0 || b < 0) return false;
    if (size_t(offset) < received_) {
      if (dest[i] != (a * 16 + b)) return false;
    } else
      dest[i] = a * 16 + b;
  }
  if (size_t(offset) == received_) received_ += count;
  return true;
}

bool BootModel::save() {
  if (!staging_ || received_ != pending_.size) return false;
  const uint8_t* p = staging_.get() + sizeof(Meta);
  if (crc32_model(p, received_) != pending_.crc || !compatible(p, received_))
    return false;
  nvs_handle_t h;
  if (nvs_open("xmos_wake", NVS_READWRITE, &h) != ESP_OK) return false;
  bool ok = nvs_set_blob(h, "model", staging_.get(),
                         sizeof(Meta) + received_) == ESP_OK &&
            nvs_commit(h) == ESP_OK;
  nvs_close(h);
  if (ok) staging_.reset();
  return ok;
}

bool BootModel::clear_saved() {
  nvs_handle_t h;
  if (nvs_open("xmos_wake", NVS_READWRITE, &h) != ESP_OK) return false;
  staging_.reset();
  esp_err_t e = nvs_erase_key(h, "model");
  bool ok =
      (e == ESP_OK || e == ESP_ERR_NVS_NOT_FOUND) && nvs_commit(h) == ESP_OK;
  nvs_close(h);
  return ok;
}

void BootModel::update() {
  uint32_t now = millis();
  if ((ready_ || rejected_) && now - last_check_ < 1500) return;
  if (!kit_->can_proceed() || kit_->is_failed()) return;
  last_check_ = now;
  uint8_t req[] = {0xf1, 0xd2, 6}, reply[6];
  if (kit_->write(req, sizeof(req)) != i2c::ERROR_OK ||
      kit_->read(reply, sizeof(reply)) != i2c::ERROR_OK || reply[0])
    return;
  ready_ = reply[1] == 3;
  if (reply[1] == 4 && !rejected_)
    ESP_LOGE(TAG, "XMOS rejected %s; clear or replace saved model and reboot",
             label_.c_str());
  rejected_ = reply[1] == 4;
  if (reply[1] == 0) {
    uint8_t begin[] = {0xf1, 0x53, 16, 0, 0, 0, 0, 0, 0, 0,
                       0,    0,    0,  0, 0, 0, 0, 0, 0};
    put32(begin + 3, active_.size);
    put32(begin + 7, active_.crc);
    put32(begin + 11, active_.cutoff);
    put32(begin + 15, active_.window);
    kit_->write(begin, sizeof(begin));
  } else if (reply[1] == 1) {
    uint32_t offset = u32(reply + 2);
    if (offset >= active_.size) return;
    size_t n = std::min<size_t>(192, active_.size - offset);
    uint8_t packet[199] = {0xf1, 0x54, uint8_t(n + 4)};
    put32(packet + 3, offset);
    memcpy(packet + 7, data_ + offset, n);
    kit_->write(packet, n + 7);
  }
}
}  // namespace esphome::xmos_wake
