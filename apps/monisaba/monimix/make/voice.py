#!/usr/bin/env python3
"""Makes the recordings of apps/monisaba/monimix with Supertonic 3:  voice.py <folder with its model> [names, or the letter of a whole deck]"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "monipath/make"))
from speak import record
from words import ALL, WORDS

LINES = {
    "hello": ("saba", "사바 박사의 글자 합체 연구소에, 어서 와!"),
    "choose": ("moni", "그림자를 누르면, 숨은 낱말을 만들 수 있어."),
    "merge": ("moni", "맞는 짝을 끌어다가, 찰싹 붙여 줘."),
    "oops": ("saba", "어라, 다른 글자가 됐네!"),
    "putin": ("saba", "두 글자를, 마법 냄비에 퐁당 넣어 줘."),
    "stir": ("saba", "이제 손가락으로, 빙글빙글 저어 줘."),
    "reel": ("moni", "돌림판을 위아래로 돌려서, 똑같은 글자를 만들어 봐."),
    "pull": ("saba", "글자를 꾹 잡고, 쭉 당겨서 떼어 봐."),
    "train": ("moni", "글자를 차례대로, 기차에 태워 줘."),
    "sticker": ("moni", "짠! 낱말 도감에 새 그림을 붙였어."),
}
for n, s in enumerate(ALL):
    LINES[f"y{n}"] = ("moni", s + "!" if s in "허흐" else s)     # these two are said twice when they are said slowly
for i, w in enumerate(WORDS):
    LINES[f"w{i}v"] = ("moni", w)
CALLS = """합체!|합체 성공!|글자 로봇, 합체!|찰칵! 도킹 완료!|합체핑, 등장이다 츄!|츄츄, 붙어라 얍!|짝꿍을 찾았다!|퐁! 새 글자다!|변신 완료!|글자 파워, 업!|찰떡같이 붙었다!|에너지가 가득 찼다!
뿅! 나타났다!|천재 박사님이다!|딱 맞았어!|번쩍번쩍, 글자 빔!"""
SABA = """합체! 변신! 글자 로봇 출동! 그런데 배고파.|나는 사바 박사핑! 글자를 섞는다 츄!|마법 냄비야, 물고기도 만들어 줄래?|글자가 진화했다! 도감에 등록 완료!|연구는 끝났다! 이제 간식 시간이다!
정의의 이름으로, 글자를 합체시키겠다!|백만 볼트 글자 완성! 찌릿찌릿!|이 낱말, 내가 만들었다고 자랑해야지!|노는 게 제일 좋아! 합체는 더 좋아!|사랑의 힘으로 붙어라, 하츄! 아니, 사바츄!|다음 글자, 너로 정했다!|비밀 연구소의 비밀은, 간식 창고야!"""
MONI = """합체 요정 모니핑이야! 정말 잘했어, 츄!|하츄핑도 이 낱말은 처음 봤을걸?|반짝반짝, 낱말 변신! 짠!|글자 친구들이 손을 꼭 잡았네!|이제 책에서 이 글자를 찾아볼까?|글자 기차가 칙칙폭폭 떠납니다!
사바 박사님, 냄비에 꼬리 빠졌어!|둘이 만나면, 새로운 글자가 태어나!|마법의 가루가 없어도, 넌 할 수 있어!|도감이 가득 차면, 진짜 글자 마스터야!"""
for at, who, texts in (("m", "saba", CALLS), ("j", "saba", SABA), ("k", "moni", MONI)):
    for i, t in enumerate(texts.replace("\n", "|").split("|")):
        LINES[f"{at}{i}"] = (who, t)
if __name__ == "__main__":
    record(Path(__file__).resolve().parents[1] / "voice", LINES, {"moni": "F3", "saba": "F1"}, sys.argv[1], sys.argv[2:])
