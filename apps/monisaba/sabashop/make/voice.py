#!/usr/bin/env python3
"""Makes the recordings of apps/monisaba/sabashop with Supertonic 3:  voice.py <folder with its model> [names, or the letter of a whole deck]"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "monipath/make"))
from speak import record

HOW_MANY = "한 두 세 네 다섯 여섯 일곱 여덟 아홉 열".split()
# Who comes, with which voice, what they want and how that is counted, and what they say when they have it.
GUESTS = (
    ("rabbit", "F2", "당근", "개", ("깡충깡충, 신난다!", "당근 당근, 당연히 최고지!", "토끼는 다 먹고 달나라로 간다!")),
    ("bear", "M1", "쿠키", "개", ("곰 세 마리가 다 같이 먹을게!", "음, 달콤한 쿠키 냄새!", "배가 볼록볼록, 곰곰핑이다!")),
    ("fox", "F4", "딸기", "개", ("여우야 여우야, 딸기 먹는다!", "새콤달콤, 딸기핑이 된 기분이야!", "캐치! 맛있는 딸기를 잡았다!")),
    ("penguin", "M4", "물고기", "마리", ("노는 게 제일 좋아! 먹는 건 더 좋아!", "뒤뚱뒤뚱, 친구들한테 자랑해야지!", "얼음 나라에 가져갈게. 하나도 안 춥거든!")),
    ("dino", "M2", "사과", "개", ("크앙! 아니, 고맙습니다!", "공룡 파워, 충전 완료!", "쿵쾅쿵쾅, 공룡 친구들 모여라!")),
    ("unicorn", "F5", "컵케이크", "개", ("반짝반짝, 변신! 컵케이크핑!", "무지개를 타고 다시 올게, 츄!", "행복해져라, 츄츄!")),
)
LINES = {
    "hello": ("saba", "어서 오세요! 사바의 간식 가게입니다."),
    "open": ("saba", "커다란 화살표를 누르면, 가게 문이 열려!"),
    "serve": ("saba", "손님이 말한 만큼 바구니에 담고, 종을 땡 눌러 줘."),
    "less": ("saba", "어라, 조금 모자라. 더 담아 줘."),
    "more": ("saba", "우와, 너무 많아. 몇 개 덜어 줘."),
    "count": ("moni", "하나씩 톡톡 눌러서, 세어 봐."),
    "howmany": ("moni", "모두 몇 개일까? 숫자를 골라 봐."),
    "throw": ("saba", "뒤로 쭉 당겼다가 놓으면, 슝 날아가!"),
    "miss": ("saba", "앗, 빗나갔다! 다시 한 번!"),
    "stones": ("moni", "일부터 차례차례 밟고, 강을 건너자."),
    "write": ("moni", "나를 데리고, 숫자 길을 따라 걸어 줘."),
    "again": ("moni", "괜찮아. 여기서 다시 걷자."),
    "gift": ("saba", "오늘 장사 끝! 선물 상자를 하나 골라 봐."),
    "got": ("moni", "짠! 새 장난감이다! 선반에 올려 둘게."),
    "shelf": ("moni", "여기에는 장사를 마치면 받는 선물을 올려 둘 거야."),
}
for i, t in enumerate("하나 둘 셋 넷 다섯 여섯 일곱 여덟 아홉 열".split()):
    LINES[f"c{i + 1}"] = ("saba", t)
for i, t in enumerate("일 이 삼 사 오 육 칠 팔 구 십".split()):
    LINES[f"s{i + 1}"] = ("moni", t)
for g, (who, _, food, unit, thanks) in enumerate(GUESTS):
    for i, n in enumerate(HOW_MANY):
        LINES[f"o{g * 10 + i}"] = (who, f"{food} {n} {unit} 주세요!")
    for i, t in enumerate(thanks):
        LINES[f"t{g * 3 + i}"] = (who, t)
SABA = """백 점 만점에, 간식 만 점!|나는 계산핑! 숫자를 먹고 산다 츄!|사바의 계산기는 바로 이 발가락이지!|물고기 하나, 둘, 셋! 어, 하나는 내가 먹었다.|사바 사장님, 레벨 업!
숫자 구조대 출동! 하나, 둘, 셋, 넷!|오늘은 내가 요리사! 내일도 내가 요리사!|숫자를 잡았다! 도감에 넣어야지!|무한한 간식, 저 너머로!|합체! 하나랑 하나가 만나면, 둘!
비비디 바비디, 간식 나와라!|정의의 이름으로, 거스름돈을 주겠다!|나는 간식왕이 될 고양이다!|사랑의 숫자 파워, 하츄! 아니, 사바츄!"""
MONI = """숫자 요정 모니핑이 도와줄게, 츄!|하츄핑도 이렇게는 못 셀걸?|반짝반짝, 숫자 변신! 짠!|사바야, 손님 간식을 먹으면 어떡해!|넌 이제 숫자 마스터야!
도깨비도 깜짝 놀라 숫자를 까먹었대!|마법의 숫자야, 빛나라! 얍!|아기 상어도 줄을 서서 기다린대!|공룡보다 빠르고, 번개보다 정확해!|숫자 버스가 출발합니다! 다음 손님 타세요!"""
for at, who, texts in (("j", "saba", SABA), ("k", "moni", MONI)):
    for i, t in enumerate(texts.replace("\n", "|").split("|")):
        LINES[f"{at}{i}"] = (who, t)
if __name__ == "__main__":
    record(Path(__file__).resolve().parents[1] / "voice", LINES, {"moni": "F3", "saba": "F1", **{g[0]: g[1] for g in GUESTS}}, sys.argv[1], sys.argv[2:])
