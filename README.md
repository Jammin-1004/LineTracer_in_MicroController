
https://github.com/user-attachments/assets/c671b9c3-a0c9-4b6b-8079-8fa6831d93e5
<div align="center">

# KNU Line Tracer

**Raspberry Pi Pico 기반 고속 라인트레이서**

2026 · Microcontroller Project · Kyungpook National University

![Platform](https://img.shields.io/badge/Platform-Raspberry%20Pi%20Pico-C51A4A?style=flat-square&logo=raspberrypi&logoColor=white)
![Language](https://img.shields.io/badge/Language-C-A8B9CC?style=flat-square&logo=c&logoColor=white)
![Control](https://img.shields.io/badge/Control-500%20Hz-2563EB?style=flat-square)
![Logging](https://img.shields.io/badge/Logging-100%20Hz-0F766E?style=flat-square)

[주행 영상](#driving-demo) · [시스템 구성](#system-architecture) · [빌드 방법](#build--run)

</div>

---

## Driving Demo


https://github.com/user-attachments/assets/f76b2844-1d0a-47f8-8135-d1946c6683fc

<img width="1448" height="1086" alt="굵은 KNU형 라인트랙" src="https://github.com/user-attachments/assets/77615b96-0046-41d5-b0a5-d177fdd7d2d7" />

**주행 결과: 1위 · 1조 · 2차 시도**

[![KNU track — click to watch the driving demo](assets/knu-track.png)](demo/group-1-second-run.mp4)

<p align="center">
  <a href="demo/group-1-second-run.mp4"><strong>▶ 주행 영상 재생 (24초)</strong></a>
  &nbsp;·&nbsp;
  <a href="https://github.com/Jammin-1004/LineTracer_in_MicroController/raw/refs/heads/main/demo/group-1-second-run.mp4">MP4 다운로드</a>
</p>

> 위 트랙 이미지를 클릭하면 원본 주행 영상 페이지로 이동합니다. 이미지는 영상 프레임이 아닌 KNU형 주행 트랙입니다. 순위는 제공 영상의 파일명 기준입니다.

## Overview

KNU 형태의 복합 트랙을 주행하는 **IR 센서 기반 라인트레이서**입니다. 코너 및 U턴에서의 주행 보정, 실시간 모터 제어, Flash 기반 데이터 로깅과 USB를 통한 CSV 추출을 구현했습니다.

| Control loop | Motor PWM | Data logging | Recording window |
| :---: | :---: | :---: | :---: |
| **500 Hz** | **1 kHz** | **100 Hz** | **70 s** |
| 2 ms | 1 ms | 10 ms | 최대 7,001개 샘플 |

## System Architecture

```mermaid
flowchart LR
    A[IR Sensors] --> B[RP2040]
    E[GP0 Button] --> B
    V[VSYS ADC] --> B
    B --> C[PWM Motor Control]
    C --> D[Left / Right Motors]
    B --> F[Flash Logging]
    F --> G[Virtual FAT12 Disk]
    G --> H[USB MSC / CSV]
```

### 01 · Motion Control

- 2개의 디지털 IR 센서와 상태 기반 주행 제어
- 소프트 피벗에서 일반 피벗으로 전환하여 회전 보정
- 라인 재획득 시 역방향 제동 또는 직진 보정
- 라인 이탈 시 마지막 회전 방향 유지 및 U턴 대응 규칙
- GP0 버튼 인터럽트와 30 ms 릴리스 디바운스를 이용한 정지·재개

### 02 · Data Acquisition

- 10 ms 간격으로 시간, 센서 상태, 주행 명령 및 VSYS 전압 기록
- GP29 / ADC3의 내부 1/3 분압을 이용한 공급 전압 측정
- Flash 64 KiB 슬롯 2개와 CRC32 기반 완료 기록 검증

### 03 · USB Data Export

- USB 연결 감지 시 모터 정지 및 데이터 조회 모드로 전환
- TinyUSB MSC와 읽기 전용 FAT12 가상 디스크
- 별도 시리얼 통신 프로그램 없이 파일 탐색기에서 CSV 확인

## Hardware & GPIO

| Component | GPIO | Function |
| :--- | :---: | :--- |
| Left IR sensor | GP17 | Digital input |
| Right IR sensor | GP18 | Digital input |
| Right motor (A) | GP10, GP11 | PWM output |
| Left motor (B) | GP12, GP13 | PWM output |
| Start / Stop button | GP0 | Active-low input |
| VSYS voltage | GP29 / ADC3 | Analog input |

IR 센서는 검은색 감지 시 HIGH로 설정되어 있습니다.

## Repository Structure

```text
LineTracer_in_MicroController/
├── assets/
│   └── knu-track.png
├── demo/
│   └── group-1-second-run.mp4
├── main.c                  # 진입점 및 모드 전환
├── drive.c                 # 센서 / PWM / 주행 상태 제어
├── capture.c               # 버튼 / ADC / 제어 주기 / 기록
├── storage.c               # Flash 기록 및 CRC 검증
├── disk.c                  # FAT12 및 CSV 생성
├── usb.c                   # TinyUSB MSC
├── run70.h                 # 공통 설정 및 인터페이스
├── tusb_config.h           # TinyUSB 설정
├── CMakeLists.txt
├── pico_sdk_import.cmake
└── README.md
```

## Build & Run

**Environment:** Raspberry Pi Pico (RP2040) · Pico SDK 2.3.1 · Arm GNU Toolchain 15_2_Rel1 · CMake

Pico SDK 및 ARM GCC를 설치하고, Pico SDK 경로를 환경 변수 `PICO_SDK_PATH`에 설정합니다. VS Code를 사용하는 경우 Raspberry Pi Pico 확장을 설치하여 개발 환경을 구성할 수 있습니다.

```bash
git clone https://github.com/Jammin-1004/LineTracer_in_MicroController.git
cd LineTracer_in_MicroController
cmake -S . -B build -DPICO_BOARD=pico
cmake --build build
```

1. Pico를 BOOTSEL 모드로 연결합니다.
2. 생성된 `build/LineTracer70.uf2` 파일을 복사합니다.
3. 실제 주행 전 바퀴를 들어 올린 상태에서 센서, 모터 방향 및 버튼 동작을 확인합니다.
4. USB 없이 부팅하면 주행 모드로 진입합니다. 부팅 LED 점멸 중 GP0 버튼을 누르면 대기 상태로 전환되며, 다음 입력으로 주행을 시작합니다.
5. 주행 후 USB에 연결하면 기록 데이터를 조회할 수 있습니다.

## Log Output

| File | Description |
| :--- | :--- |
| `INFO.TXT` | 주행 정보 및 스톱워치 요약 |
| `RUN70.CSV` | 가장 최근 완료된 주행 기록 |
| `PARTIAL.CSV` | 미완료 주행 기록 (존재하는 경우) |

```csv
time_ms,left_black,right_black,command,vsys_mv,event
```

70초는 데이터 기록 구간이며, 자동 주행 종료 시간은 아닙니다.

---

<div align="center">

**Kyungpook National University · Robotics Engineering**

Microcontroller Project · 2026

</div>

원본 펌웨어 소스 및 CMake 빌드 설정은 유지했습니다. IDE별 설정과 빌드 산출물은 저장소에 포함하지 않습니다. 별도 라이선스는 지정하지 않았으며, 현재 환경에서 펌웨어 재빌드 및 실기기 검증은 수행하지 않았습니다.
