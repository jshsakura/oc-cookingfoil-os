# CookingFoil OS (ESP32)

> [English](README.md)

[CookingFoil](https://github.com/jshsakura/oc-cookingfoil)의 **ESP32 전용 OS**입니다. 개인 쿠킹호일 서버(허브)에 Wi-Fi로 연결해 게임을 내려받고, 자동으로 압축해 오프라인에서도 바로 즐길 수 있는 초소형 게임기 운영체제입니다.

## 지원 기기

| 보드 | 칩 | 화면 | 플래시 | 게임 저장 공간 |
|---|---|---|---|---|
| **Waveshare ESP32-S3-Touch-AMOLED-1.75C** | ESP32-S3R8 (8MB PSRAM) | 1.75" 466×466 원형 AMOLED | 32MB | 약 26MB |
| **Waveshare ESP32-S3-Touch-AMOLED-1.75** | ESP32-S3R8 (8MB PSRAM) | 1.75" 466×466 원형 AMOLED | 16MB | 약 10MB |
| **Waveshare ESP32-P4 7인치 태블릿** *(개발 중)* | ESP32-P4 + ESP32-C6 | 7" 1024×600 IPS | 32MB | — |

**1.75 (16MB)**와 **1.75C (32MB)** 모두 동일한 메인 펌웨어(`cookingfoil-os-s3.bin`)를 공용으로 사용하며, 처음 설치할 때 플래시 용량에 맞는 파티션 테이블만 다르게 올라갑니다.

## 주요 기능

- **지원 게임**: 게임보이 / 게임보이 컬러(`gnuboy`), 패미컴(`nofrendo`), WASM-4 카트리지(`WAMR`), 전체 화면 `.foil` 앱
- **Rust 자동 게임 압축**: 기기가 쉬는 동안 내려받은 게임을 평균 **44% 크기**로 자동 압축하고, 플레이할 때 필요한 블록만 즉시 풀어 저장 공간을 크게 아낍니다.
- **쿠킹호일 허브 연동**: 휴대폰 QR로 Wi-Fi·허브 연결, 게임 목록·표지 포스터·설명·세이브 동기화, 음성·대화 기능
- **안전 무선 업데이트 (Wi-Fi OTA)**: 메인 OS 5MB(`ota_0`) + 소형 안전 업데이터 896KB(`ota_1`) 구조로 저장 공간을 최대화하면서도, 업데이트 중 전원이 꺼져도 벽돌이 되지 않습니다. 기기의 **설정 → 버전**에서 바로 업데이트할 수 있습니다.
- **시계·편의 기능**: 다양한 잠금 화면 시계 및 날씨, 시간대별 자동 밝기, 터치 보정, 블루투스 시간 동기화, 저장 공간 정리

## 설치 방법

### 1. 웹에서 USB로 원클릭 설치 (권장)

PC의 Chrome 또는 Edge에서 내 쿠킹호일 서버의 **ESP32** 탭 → **CookingFoil OS**를 열고 **웹에서 USB로 설치**를 이용합니다.

- **처음 설치 · 파티션 자동 설정**: 연결된 보드가 16MB(`1.75`)인지 32MB(`1.75C`)인지 자동으로 감지해 부트로더·파티션 테이블·메인 OS·안전 업데이터까지 한 번에 설치합니다.
- **USB 업데이트 (게임 유지)**: `ota_0`(`0x20000`)만 덮어써서 게임과 세이브를 그대로 유지합니다.

### 2. 명령줄 (`esptool`) 설치

[GitHub Releases](https://github.com/jshsakura/oc-cookingfoil-os/releases)에서 릴리스 파일을 내려받습니다.

**이미 설치된 보드 업데이트 (게임·세이브 유지):**
```bash
esptool --chip esp32s3 write-flash 0x20000 cookingfoil-os-s3.bin
```

**처음 설치 (32MB 1.75C 기준 — 16MB 1.75는 `partition-table-16mb.bin`과 `--flash-size 16MB` 사용):**
```bash
esptool --chip esp32s3 erase-flash
esptool --chip esp32s3 write-flash --flash-mode dio --flash-freq 80m --flash-size 32MB \
  0x0 bootloader.bin \
  0x8000 partition-table-32mb.bin \
  0xf000 ota_data_initial.bin \
  0x20000 cookingfoil-os-s3.bin \
  0x520000 cookingfoil_updater.bin
```

## 폴더 구조

```
core/                   공통 OS, LVGL 화면, 에뮬레이터, 허브 연동, Rust 압축 연동
rust/inkpress/          Rust 블록 게임 압축기 및 에셋 패커
ports/esp32s3-round/    Waveshare ESP32-S3 1.75 / 1.75C 펌웨어 및 16MB/32MB 파티션 테이블
ports/esp32s3-updater/  896KB 소형 안전 무선 업데이터 (ota_1)
ports/esp32p4-tablet/   ESP32-P4 7인치 태블릿 포트 (개발 중)
ports/host/             PC 시뮬레이터 및 자동 화면·단위 테스트
ports/web/              WebAssembly 웹 미리보기 빌드
docs/                   설계 문서 및 .foil 앱 형식 설명
```

자세한 설계는 [docs/PLAN.md](docs/PLAN.md)와 [docs/FOIL.md](docs/FOIL.md)를 참고해 주세요.
