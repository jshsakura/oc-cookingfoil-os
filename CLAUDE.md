# CookingFoil OS 작업 규칙

## 새 버전을 올릴 때
1. `core/app.h`의 `FOIL_VERSION`을 올린다. 원형과 태블릿이 번호를 함께 쓰므로 먼저 `origin/main`의 번호를 확인한다.
2. `ports/web/notes.json` 맨 위에 그 버전의 업데이트 노트를 적는다. 이 파일 하나를 사이트와 기기가 같이 쓴다.
   - `on`은 원형만이면 `round`, 태블릿만이면 `tablet`, 둘 다면 `both`다. 둘 다인 버전에서 한 기기만 바뀐 줄은 `{"on": "round", "text": "..."}`로 적는다.
   - `ko`와 `en`에 같은 내용을 적는다. 쓰는 사람이 느끼는 변화만 짧은 합니다체로 적고, 코드 이야기는 적지 않는다.
   - 공개되는 글이다. 비공개 앱과 게임, 개인 이름은 적지 않는다.
3. `python3 tools/notes.py`로 검사한다. 지금 버전의 노트가 없으면 실패한다.
4. 허브에 올릴 때 `python3 tools/notes.py --manifest <새 manifest> round`(또는 `tablet`)로 바뀐 점을 넣는다. 기기의 바뀐 점 창이 이 글을 보여 준다.
5. 사이트에도 `notes.html`과 `notes.json`을 올린다.
