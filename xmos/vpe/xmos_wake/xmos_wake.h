#pragma once
#include "esphome/components/voice_kit/voice_kit.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"

namespace esphome::xmos_wake {
class BootModel : public PollingComponent {
 public:
  void configure(voice_kit::VoiceKit* kit, const uint8_t* data, size_t size,
                 uint32_t crc, uint32_t cutoff, uint32_t window,
                 const char* label);
  void setup() override;
  void update() override;
  const char* label() const { return label_.c_str(); }
  bool ready() const { return ready_; }
  bool begin_upload(std::string label, int size, uint32_t crc, int cutoff,
                    int window);
  bool chunk(int offset, const std::string& hex);
  bool save();
  bool clear_saved();

 private:
  struct Meta {
    uint32_t size, crc, cutoff, window;
    char label[64];
  };
  using Bytes = RAMUniquePtr<uint8_t[]>;
  voice_kit::VoiceKit* kit_{};
  const uint8_t* data_{};
  Meta active_{}, pending_{};
  Bytes stored_, staging_;
  size_t received_{};
  std::string label_;
  uint32_t last_check_{};
  bool ready_{}, rejected_{};
};
}  // namespace esphome::xmos_wake
