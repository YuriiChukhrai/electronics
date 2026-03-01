# IoT-4: ESP32-CAM Live Streaming

An embedded firmware project for the **AI-Thinker ESP32-CAM** module that provides HTTP-based live video streaming with a web interface.

## Overview

This project transforms an ESP32-CAM into a networked IP camera with:
- **Live MJPEG video streaming** over HTTP
- **Web-based UI** for viewing the camera feed
- **Individual frame capture** endpoint
- **PSRAM support** for optimized frame buffering and higher quality JPEG compression
- **Static IP configuration** for reliable network connectivity

## Hardware

- **Board**: AI-Thinker ESP32-CAM (PSRAM variant)
- **Camera Sensor**: OV2640 or OV3660 (sensor-specific optimizations included)
- **Build Framework**: Arduino + PlatformIO
- **Flash Memory**: 4MB (with PSRAM for enhanced performance)

## Features

| Feature | Details |
|---------|---------|
| **Streaming** | MJPEG multipart stream at `/stream` endpoint |
| **Capture** | Single frame JPEG download at `/capture` endpoint |
| **Web UI** | Responsive HTML5 interface with fullscreen stream |
| **Resolution** | SVGA (800×600) with configurable quality (10-63 JPEG quality) |
| **Frame Buffer** | Dual buffering (with PSRAM) or single buffering (without) |
| **PSRAM Detection** | Automatic optimization based on available PSRAM |

## Project Structure

```
IoT-4/
├── platformio.ini           # Build configuration & dependencies
├── src/
│   ├── main.cpp             # Entry point: camera setup & WiFi init
│   ├── app_httpd.cpp        # HTTP server handlers & streaming logic
│   ├── camera_pins.h        # AI-Thinker pin definitions
│   └── camera_index.h       # HTML/CSS for web UI (embedded)
├── include/                 # Custom header files (if needed)
├── lib/                     # Private libraries
├── test/                    # Unit tests (PlatformIO Test Runner)
└── clean.sh                 # Build cleanup script
```

## Getting Started

### 1. Prerequisites

- **PlatformIO CLI** or VS Code with PlatformIO extension
- **Board Support**: ESP32 (espressif32 platform)
- **USB-to-Serial Driver**: CH340 or similar (for AI-Thinker)
- **Python 3.6+** (for esptool)

### 2. Configuration

Before building, update WiFi credentials in `src/main.cpp`:

```cpp
const char* ssid = "YOUR_SSID";
const char* password = "YOUR_PASSWORD";
IPAddress local_IP(192, 168, 0, 151);    // Change to your desired IP
IPAddress gateway(192, 168, 0, 1);       // Your router's IP
IPAddress subnet(255, 255, 255, 0);
```

### 3. Build & Upload

```bash
# Build
pio run

# Upload to device (ensure USB connection)
pio run -t upload

# Monitor serial output (Ctrl+C to exit)
pio device monitor
```

## Usage

Once uploaded and connected to WiFi:

1. **Access the camera**:
   - Open browser to `http://<your-esp-ip>/` (e.g., `http://192.168.0.151/`)
   - View live MJPEG stream in the web UI

2. **Get current frame**:
   - JPEG snapshot: `http://<your-esp-ip>/capture`

3. **Direct stream access**:
   - MJPEG stream: `http://<your-esp-ip>/stream`
   - Use with VLC: `Media → Open Network Stream → http://<your-esp-ip>/stream`

## Build Configuration

### platformio.ini

```ini
[env:esp32cam]
board = esp32cam
framework = arduino
platform = espressif32

# Camera resolution & quality (configurable)
# FRAMESIZE_SVGA: 800×600
# JPEG quality: 10 (best) to 63 (worst)

# PSRAM optimizations
board_build.f_flash = 80000000L
board_build.flash_mode = qio
build_flags = 
    -DBOARD_HAS_PSRAM 
    -mfix-esp32-psram-cache-issue
    -Isrc/
    -DCONFIG_HTTPD_MAX_REQ_HDR_LEN=1024
```

## Camera Sensor Support

The code includes automatic optimizations for different OV sensor variants:

- **OV3660**: Vertical flip, brightness/saturation adjustment
- **OV2640**: Standard configuration
- **OV5640**: Supported (model-dependent adjustments in `setup()`)

Adjust `CAMERA_MODEL_*` defines in `src/main.cpp` if using a different board variant.

## Performance Notes

- **With PSRAM**: Dual frame buffer, JPEG quality 10 (best)
- **Without PSRAM**: Single frame buffer, JPEG quality 12 (good)
- **Frame Rate**: ~10–15 fps at SVGA (depends on network bandwidth and client)
- **Stream Bandwidth**: ~500 KB/s to 2 MB/s (varies with motion & compression)

## Troubleshooting

| Issue | Solution |
|-------|----------|
| WiFi connection fails | Check SSID/password in `main.cpp`; verify 2.4GHz network |
| Camera not detected | Reset board via USB; check CH340 driver installation |
| Stream is choppy | Reduce JPEG quality or lower FRAMESIZE (QVGA = 320×240) |
| No PSRAM detected | Board may not have PSRAM IC; firmware will use single buffering |
| IP address mismatch | Update static IP config to match your network subnet |

## Future Enhancements

- [ ] RTSP streaming support
- [ ] Motion detection with SD card recording
- [ ] OTA firmware updates
- [ ] Multi-camera mesh networking
- [ ] MQTT telemetry integration
- [ ] Web-based camera settings UI

## Dependencies

Managed by PlatformIO (`lib_deps` in platformio.ini):

- **esp32-camera** — Camera driver for ESP32 modules
- **Arduino** — Core framework & HAL

## License

Check the repository root for licensing information.

---

**Project Location**: `/Users/yuric/Documents/work-space/electronics/IoT-4/`  
**Last Updated**: 2026-03-01
