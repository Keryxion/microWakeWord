"""Install a compatible TFLite model for the next Voice PE boot."""
import argparse
import asyncio
import json
import os
from pathlib import Path
import zlib

from aioesphomeapi import APIClient


async def upload(args):
    if not args.clear:
        path = args.model
        settings = {}
        label = args.label
        if path.suffix.lower() == ".json":
            manifest = json.loads(path.read_text())
            settings = manifest["micro"]
            if settings["feature_step_size"] != 10 or settings["tensor_arena_size"] > 32768:
                raise ValueError("This firmware supports a 10 ms feature step and a 32768-byte arena")
            label = label or manifest.get("label") or manifest["wake_word"]
            path = path.parent / manifest["model"]
        data = path.read_bytes()
        label = label or path.stem
        cutoff = args.cutoff if args.cutoff is not None else settings.get("probability_cutoff", 0.91)
        window = args.window if args.window is not None else settings.get("sliding_window_size", 5)
        if not 12 <= len(data) <= 65536 or data[4:8] != b"TFL3":
            raise ValueError("Expected a TFL3 model of at most 65536 bytes")
        if not 0 < cutoff <= 1 or not 1 <= window <= 32 or not 1 <= len(label.encode()) <= 63:
            raise ValueError("Invalid cutoff, smoothing window, or keyword label")
        crc = zlib.crc32(data)
    client = APIClient(args.host, 6053, "", noise_psk=os.getenv("ESPHOME_API_KEY"))
    await client.connect(login=True)
    try:
        _, services = await client.list_entities_services()
        actions = {s.name: s for s in services}

        async def call(name, **values):
            result = await client.execute_service(actions["wake_model_" + name], values, return_response=True)
            if result is None or not result.success:
                raise RuntimeError(f"Device rejected wake_model_{name}")

        if args.clear:
            await call("clear")
            print("Hey Arya will load at the next boot.")
            return
        await call("begin", label=label, size_bytes=len(data), crc32=crc if crc < 2**31 else crc - 2**32,
                   cutoff_q16=max(1, round(cutoff * 65536)), window=window)
        for offset in range(0, len(data), 512):
            await call("chunk", offset=offset, hex_data=data[offset:offset + 512].hex())
        await call("save")
        print(f"Saved {label} ({len(data)} bytes). Reboot the Voice PE to activate it.")
    finally:
        await client.disconnect()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host")
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--model", type=Path, help="local .tflite or microWakeWord manifest JSON")
    group.add_argument("--clear", action="store_true", help="restore built-in Hey Arya on next boot")
    parser.add_argument("--label")
    parser.add_argument("--cutoff", type=float)
    parser.add_argument("--window", type=int)
    asyncio.run(upload(parser.parse_args()))
