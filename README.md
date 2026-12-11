# KNU Line Tracer

**Raspberry Pi Pico 기반 라인트레이서**

경북대학교 로봇공학과 · 마이크로컨트롤러 프로젝트 (2026)

![RP2040](https://img.shields.io/badge/MCU-RP2040-C51A4A?style=flat-square)
![C](https://img.shields.io/badge/Language-C-A8B9CC?style=flat-square)
![Pico SDK](https://img.shields.io/badge/Pico%20SDK-2.3.1-555555?style=flat-square)

## Driving Demo

**주행 결과: 1위 · 1조 · 2차 시도**

https://github.com/user-attachments/assets/f76b2844-1d0a-47f8-8135-d1946c6683fc

[원본 주행 영상 (MP4)](demo/group-1-second-run.mp4)

<div align="center">
  <img src="assets/knu-track.png" width="560" alt="KNU형 주행 트랙">
  <p><em>KNU Line Track</em></p>
</div>

## Overview

두 개의 IR 센서를 이용해 KNU 형태의 트랙을 주행하는 라인트레이서입니다. 코너와 U턴에서의 주행 안정성을 높이기 위한 상태 기반 제어와 주행 데이터를 저장·분석하기 위한 USB 데이터 추출 기능을 구현했습니다.

| 주행 제어 | 모터 PWM | 데이터 로깅 | 기록 시간 |
| :---: | :---: | :---: | :---: |
| 500 Hz | 1 kHz | 100 Hz | 최대 70초 |

## System Architecture

```mermaid
flowchart LR
    A["IR Sensors / Button"] --> B["RP2040"]
    V["VSYS ADC"] --> B
    B --> C["PWM Motor Control"]
    C --> D["DC Motors"]
    B --> E["Flash Logging"]
    E --> F["USB MSC / CSV"]
```

| 기능 | 구현 내용 |
| :--- | :--- |
| 주행 제어 | IR 센서 기반 라인 추종, 피벗 회전, 역방향 제동 및 U턴 보정 |
| 데이터 수집 | 센서 상태, 주행 명령, 경과 시간, 공급 전압 기록 |
| 데이터 저장 | Flash 64 KiB 슬롯 2개, CRC32 검증 |
| 데이터 추출 | TinyUSB MSC 및 읽기 전용 FAT12 가상 디스크 |

## Hardware

| 구성 | GPIO |
| :--- | :--- |
| 좌 / 우 IR 센서 | GP17 / GP18 |
| 우측 모터 | GP10, GP11 |
| 좌측 모터 | GP12, GP13 |
| 시작 / 정지 버튼 | GP0 |
| VSYS 전압 측정 | GP29 (ADC3) |

## Source Code

| 파일 | 역할 |
| :--- | :--- |
| [main.c](main.c) | 주행 및 USB 모드 전환 |
| [drive.c](drive.c) | 라인 추종 및 모터 제어 |
| [capture.c](capture.c) | 제어 주기, 버튼, ADC 및 데이터 수집 |
| [storage.c](storage.c) | Flash 저장 및 CRC 검증 |
| [disk.c](disk.c) | FAT12 가상 디스크 및 CSV 생성 |
| [usb.c](usb.c) | USB MSC 인터페이스 |
| [run70.h](run70.h), [tusb_config.h](tusb_config.h) | 공통 인터페이스 및 USB 설정 |

## Build & Run

Pico SDK 2.3.1 및 ARM GNU Toolchain을 설치하고 `PICO_SDK_PATH`를 설정합니다.

```bash
git clone https://github.com/Jammin-1004/LineTracer_in_MicroController.git
cd LineTracer_in_MicroController
cmake -S . -B build -DPICO_BOARD=pico
cmake --build build
```

생성된 `build/LineTracer70.uf2`를 BOOTSEL 모드의 Pico에 복사합니다. 주행 전 바퀴를 들어 올린 상태에서 센서와 모터 방향을 확인합니다.

부팅 LED 점멸 중 GP0 버튼을 누르면 대기 모드로 진입하며, 다음 입력으로 주행을 시작합니다. 주행 중에는 버튼으로 정지·재개할 수 있습니다. USB 연결 시 모터가 정지하고 기록 조회 모드로 전환됩니다.

## Data Logging

USB 연결 후 `RUN70.CSV`(완료 기록), `PARTIAL.CSV`(미완료 기록, 존재 시), `INFO.TXT`(요약 정보)를 확인할 수 있습니다.

```csv
time_ms,left_black,right_black,command,vsys_mv,event
```

> 70초는 데이터 기록 시간이며 주행 종료 제한이 아닙니다. 주행 순위는 제공 영상의 파일명 기준입니다.
