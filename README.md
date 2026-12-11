# KNU Line Tracer

Raspberry Pi Pico(RP2040)를 이용한 KNU형 트랙 라인트레이서 프로젝트입니다. 2개의 IR 센서를 이용한 주행 제어와 주행 데이터 기록, USB를 통한 CSV 데이터 추출 기능을 구현했습니다.

## Track & Demo

트랙 이미지 및 영상은 업로드 예정입니다.

- 주행 영상 (1위, 1조, 2차 시도) — 제공 파일명 기준, 1280×720, 약 24초.
- 빌드된 UF2 펌웨어 (업로드 예정)

> 주행 영상과 현재 소스의 정확한 버전 일치 여부 및 공식 주행 기록은 별도로 검증하지 않았습니다.

## 주요 기능

- IR 센서 2개 기반 라인 추종 (검은색 = 1)
- 2 ms 제어 주기 (500 Hz), 1 kHz 모터 PWM
- 소프트 피벗, 역방향 제동, 직진 보정, U턴 대응 규칙
- GP0 버튼으로 시작 대기 및 정지/재개 제어
- 10 ms 간격으로 센서 상태, 주행 명령, VSYS 전압 기록 (최대 70초 기록)
- 플래시 64 KiB 슬롯 2개 및 CRC32로 완료된 기록 검증
- TinyUSB 기반 읽기 전용 FAT12 USB 대용량 저장장치 (MSC)

## 하드웨어 핀 구성

| 기능 | GPIO |
|---|---|
| 좌측 IR 센서 | GP17 |
| 우측 IR 센서 | GP18 |
| 우측 모터 A | GP10, GP11 |
| 좌측 모터 B | GP12, GP13 |
| 정지/시작 버튼 | GP0 (내부 풀업, active-low) |
| VSYS 측정 | GP29 / ADC3 (Pico 내부 1/3 분압) |

## 저장소 구조

```text
KNU-LineTracer/
├── main.c                  # 부팅 및 주행/USB 모드 전환
├── drive.c                 # IR 센서 및 모터 제어
├── capture.c               # 버튼, ADC, 주행 기록 주기
├── storage.c               # 플래시 기록 및 CRC 검증
├── disk.c                  # FAT12 가상 디스크와 CSV 생성
├── usb.c                   # TinyUSB MSC 구현
├── run70.h                 # 공통 인터페이스와 제어 설정
├── tusb_config.h           # TinyUSB 설정
├── CMakeLists.txt          # 빌드 설정
├── pico_sdk_import.cmake   # Pico SDK 가져오기
├── .vscode/                # 원본 VS Code 프로젝트 설정
├── assets/knu-track.webp   # KNU 트랙 이미지
├── demo/group-1-second-run.mp4
└── firmware/LineTracer70.uf2
```

## 빌드 및 사용

원본 CMake 설정: Pico SDK 2.3.1, Arm toolchain 15_2_Rel1, picotool 2.3.1, `PICO_BOARD=pico`. Raspberry Pi Pico VS Code 확장 또는 Pico SDK와 ARM GCC가 설치된 환경을 사용합니다.

```bash
cmake -S . -B build -DPICO_BOARD=pico
cmake --build build
```

생성된 `build/LineTracer70.uf2` 또는 제공된 `firmware/LineTracer70.uf2`를 BOOTSEL 모드의 Pico에 복사합니다. 실제 주행 전 바퀴를 들어 올린 상태에서 센서, 모터 방향, 버튼 동작을 확인합니다.

USB 없이 전원을 연결하면 주행 모드로 진입합니다. 부팅 LED 점멸 중 GP0 버튼을 누르면 대기 모드가 되고, 다시 누르면 주행 및 기록을 시작합니다. 이후 버튼으로 정지/재개할 수 있습니다. USB 연결 시 모터를 정지하고 기록을 읽기 위한 USB 모드로 전환합니다.

## 데이터 기록

USB 연결 시 기록 상태에 따라 다음 파일을 확인할 수 있습니다.

| 파일 | 내용 |
|---|---|
| `INFO.TXT` | 주행 정보 및 스톱워치 요약 |
| `RUN70.CSV` | 가장 최근 완료된 기록 |
| `PARTIAL.CSV` | 완료되지 않은 최신 기록 (존재할 경우) |

CSV 필드: `time_ms,left_black,right_black,command,vsys_mv,event`

70초는 데이터 기록 길이이며, 소스상 기록 종료 후 자동으로 모터를 정지시키는 제한 시간은 아닙니다.

## 참고

원본 C 소스 및 빌드 설정은 수정하지 않았으며, 기존 `build/` 내 UF2만 `firmware/`로 옮겼습니다. 별도 라이선스는 제공되지 않아 임의로 지정하지 않았습니다. 현재 환경에서는 펌웨어 재빌드 및 실기기 검증을 수행하지 않았습니다.