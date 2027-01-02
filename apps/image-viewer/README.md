# 사진 보기 · CookingFoil P4 7B

Waveshare ESP32-P4-WIFI6-Touch-LCD-7B의 1024×600 가로 화면용입니다. 이 브랜치의 OS와 SD 앱을 함께 사용하세요. 기본 OS에 앱만 설치하면 전용 호출을 사용할 수 없습니다.

## 빌드와 설치

기존 P4 빌드 환경과 Python, Pillow, Foil 빌드 도구가 필요합니다. SMB를 사용하려면 OS를 구성하기 전에 저장소 루트의 .deps/libsmb2에 [libsmb2 소스](https://github.com/sahlberg/libsmb2/tree/0c773fceb7371c59c3cbbf84183ce0aa15f02e37)를 준비합니다. 해당 폴더가 없으면 SMB가 제외됩니다. 배포 시 libsmb2의 LGPL 조건을 확인하세요.

```sh
python tools/foil/build.py apps/image-viewer ImageViewer.foil
python apps/image-viewer/make_reader_font.py reader.bin
python apps/image-viewer/package.py ImageViewer.foil ImageViewer-SD.zip
```

생성된 ZIP을 SD 루트에 병합합니다. 기존 앱과 인증 파일, 글꼴은 교체 전에 백업합니다. 앱과 함께 설치되는 SHA-256 값은 실행 대상 확인용입니다. 신뢰할 수 있는 SD 카드와 빌드만 사용하세요.

## 사진과 책

- SD의 cookingfoil/photos 아래에 사진이나 책을 넣습니다. 네트워크는 사진 보기에서 SMB, WebDAV 또는 FTP를 선택합니다. 계정은 기기에서 입력합니다. FTP는 평문으로 전송하므로 신뢰하는 내부망에서만 사용하세요.
- 사진과 책은 원격에서 직접 읽습니다. 책 목차나 본문을 메모리에 올릴 수 있습니다. 작은 파일은 한 번에 전부 전송될 수 있습니다. 읽던 위치, 즐겨찾기 같은 설정은 SD에 남습니다. NAS에 파일을 쓰지 않습니다.
- 목록 한도는 폴더당 900개입니다. 폴더를 작게 나누면 첫 화면이 빨라집니다. SD 썸네일 캐시는 최대 64칸입니다. 대기 앨범 메뉴의 캐시 삭제는 무결성이 확인된 썸네일만 지웁니다. 화면을 다시 그리면서 일부가 새로 생길 수 있습니다.
- 만화는 ZIP, CBZ 또는 ZIP 구조의 CFZ 한 파일에 한 권씩 넣습니다. 256 MiB 또는 300장을 넘으면 열지 않습니다. 한도 안의 합본은 권 경계를 자동으로 판단할 수 없습니다. PC 변환은 선택 사항입니다.
- 읽는 중 화면 가운데를 누르면 한 페이지, 폭 맞춤, 두 장 펼침, 좌우 읽기 방향, 여백 제거를 선택할 수 있습니다. 끝에서 다음으로 넘기면 같은 폴더의 다음 책을 엽니다. 파일명을 01, 02 순으로 정리하세요. 이미지 확대는 최대 3배이며 드래그로 이동합니다.
- 원본 TXT는 UTF-8, BOM이 있는 UTF-16, CP949를 지원합니다. 파일당 512 KiB가 상한입니다. 비암호화 EPUB은 본문 순서대로 글만 표시합니다. 본문 구성 파일당 512 KiB, 압축을 푼 본문 및 목차 합계 4 MiB가 상한입니다. DRM, 복잡한 스타일, 삽화, 일부 문자 및 일부 XML 구조는 지원하지 않습니다.
- 텍스트는 최대 384,000자, 조판 후 300쪽 이내입니다. 글자 크기 22·26·30·34, 줄 간격 4단계, 보통·굵게, 주간·야간을 지원합니다. 서체 종류는 내장 한글 글꼴 한 계열입니다. 독서 중 조판 설정은 세션에 적용됩니다. 큰 원본은 PC에서 나눠 주세요.

## 대기 시계와 액자

1. 사진 보기에서 JPEG 폴더를 열고 대기 앨범 지정을 누릅니다. SD의 단일 앨범을 계속 쓰려면 앨범 지정을 선택합니다.
2. SD나 NAS 폴더를 섞으려면 목록 추가를 누릅니다. 최대 4폴더, 전체 300장입니다. 추가 당시의 목록을 씁니다. 네트워크 연결 정보와 임시 목록은 기기 RAM에서만 유지합니다. 목록 비우기 또는 재시작 시 이전 SD 앨범으로 돌아갑니다. 오프라인 복사본이 필요할 때만 SD 복사를 선택하세요.
3. 시계 화면 → 직접 꾸밈에서 사진 배경을 고릅니다. 사진 설정에서 5·10·25·60초, 이름순 또는 무작위, 전환 효과를 지정합니다. 세부 설정에서 페이드, 디졸브, 확대 이동을 선택할 수 있습니다. 표시 시간은 디코딩과 전송 지연만큼 길어질 수 있습니다.
4. 위치에서 기본 위치와 크기를 선택하고 세부 설정에서 좌우·상하를 각각 화면의 5%씩 최대 세 칸 보정합니다. 화면 경계에서 이동이 제한됩니다. 불투명도는 100·80·60·40%입니다. 색상, 날짜, 날씨, 배터리는 기존 시계 설정을 이용합니다.
5. 액자에는 8 MiB 이하의 일반 JPEG를 권장합니다. 프로그레시브 JPEG나 큰 사진은 PC에서 1024×600 안쪽으로 미리 줄이면 좋습니다. 인증이 거부되면 재입력이 필요합니다.

## 회귀 검사

저장소 루트에서 실행하세요. 실제 개인 자료 없이 임시 폴더와 합성 파일을 사용합니다. Windows에서 Zig로 호스트 검사를 실행한 예입니다. LVGL 경로는 P4 빌드 후 생성됩니다.

```sh
lv=ports/esp32p4-tablet/managed_components/lvgl__lvgl
zig cc -O1 -ffunction-sections -DFOIL_TABLET -DGALLERY_TEST -DLV_CONF_SKIP -DLV_USE_TJPGD=1 -Icore -I"$lv" -DGALLERY_SMB -DGALLERY_SMB_MOCK -I.deps/libsmb2/include -I.deps/libsmb2/include/smb2 tests/gallery_smb_mock.c tests/gallery_test.c ports/esp32p4-tablet/main/gallery_lan.c -lws2_32 "$lv/src/libs/tjpgd/tjpgd.c" -o gallery-test.exe
node tests/gallery_app.js ImageViewer.foil
python tests/gallery_test.py gallery-test.exe
python tests/gallery_novel.py gallery-test.exe reader.bin
python tests/gallery_books.py gallery-test.exe
python tests/media_convert_test.py gallery-test.exe
python tests/gallery_import.py
python tests/gallery_servers.py gallery-test.exe reader.bin
```

로컬 서버 테스트는 pyftpdlib, WsgiDAV, OpenSSL이 필요합니다. 호스트에서는 SMB 모의 응답을 사용합니다. 실제 NAS 계정 로그인, 패널과 터치, 물리 SD 및 패드는 기기에서 별도로 확인하세요.
