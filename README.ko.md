# Pixel Pocket

3DS용 게임보이 / 게임보이 컬러 플레이어. 에뮬레이션 코어는 Gambatte(GPLv2)를 쓰고, UI와 3DS 연동 부분은 새로 작성했습니다.

> **AI 도움으로 만들었습니다.** 코드 대부분(코어 최적화 포함)은 AI 코딩 도우미(Anthropic의 Claude)가 작성했고, 방향과 설계 결정, 실제 구형 3DS에서의 테스트는 작성자가 했습니다.

[English](README.md)

## 설치
- **CIA** (HOME 메뉴에 아이콘 표시): FBI로 `PixelPocket.cia` 설치
- **3DSX**: `PixelPocket.3dsx` → SD 카드 `/3ds/` 폴더, Homebrew Launcher에서 실행

그다음:
1. 직접 덤프한 롬(.gb / .gbc) → SD 카드 `/roms/gb/` (또는 `/roms/gbc/`, `/3ds/PixelPocket/roms/`)
2. 소리가 나려면 `/3ds/dspfirm.cdc` 필요 (DSP1 홈브류를 한 번 실행하면 생성)

게임은 포함되어 있지 않습니다.

## 코어 최적화
UI만 새로 만든 게 아니라 Gambatte 코어 안쪽을 구형 3DS(ARM11 268MHz)에 맞게 직접 고쳤습니다.
- **소리**: 출력이 바뀌는 지점만 표시하고, 리샘플러는 변화 없는 구간을 통째로 건너뜁니다(음악 많은 게임에서 효과가 가장 큼).
- **CPU 인터프리터**: 명령을 실행하는 동안 게임보이 레지스터를 ARM 레지스터에 유지합니다.
- **메모리 읽기**: 특수 카트리지 검사를 명령마다 하는 읽기 경로 밖으로 옮겼습니다.
- **노이즈 채널**: LFSR 반복 계산을 훨씬 가볍게 바꿨습니다.

매 프레임 에뮬레이터 상태·화면·소리를 해시로 비교하는 도구로, 테스트 롬 6개에서 원본 코어와 **비트 단위까지 똑같음**을 확인했습니다. 프레임당 코어 시간은 원본 대비 35~70% 줄었고, 실기 구형 3DS에서 드래곤 퀘스트 3가 30ms 이상에서 10ms 아래로 내려왔습니다. 자세한 내용은 [tools/corebench](tools/corebench/README.md).

## 조작
| 화면 | 버튼 |
|---|---|
| 목록 | A 플레이 · Y 즐겨찾기 · X 또는 탭 바 옆 ☰ 설정 · L/R 탭 · ←/→ 페이지 · START 종료 · 터치로 스크롤/선택 |
| 게임 | 게임보이 버튼 그대로 · 아래 화면 터치 버튼(저장/불러오기/빨리 감기/메뉴, 화면 크기·필터·팔레트 원클릭) · ZL 메뉴 |
| 버튼 할당 | 설정에서 X·Y·L·R 각각에 빠른 저장, 불러오기, 빨리 감기(누르는 동안/켜기·끄기), 메뉴, 화면 크기, 필터, 팔레트/색 보정 중 하나를 지정 (기본: L 메뉴, R 빨리 감기) |
| 메뉴 | ↑↓ 선택 · ←→ 값 변경 · A 실행 · B 게임으로 |

## 언어
설정의 "언어 / Language"에서 한국어 ↔ English 전환. 처음 실행 시 본체 언어를 따릅니다.

## 저장 위치
`/3ds/PixelPocket/` — `saves/`(게임 세이브 .srm/.rtc), `states/`(상태 저장 + 미리보기), `config.ini`

## 빌드
devkitARM + libctru + citro2d/citro3d 설치 후

```sh
make        # PixelPocket.3dsx
make cia    # PixelPocket.cia (makerom, bannertool 필요 — 기본 위치 ../tools)
make art    # tools/make_art.py로 icon.png, cia/banner.png 다시 그리기
```

코어 최적화와 정확도 검증 도구는 [tools/corebench](tools/corebench/README.md)에 있습니다.

## 라이선스
GPLv2 ([LICENSE](LICENSE)). 수정한 Gambatte 코어(© Sindre Aamås, libretro 기여자)를 포함하며, 바꾼 부분은 `core/gambatte/libgambatte`에 `Pixel Pocket`으로 표시되어 있습니다.
Game Boy는 Nintendo의 상표이며, 이 프로젝트는 Nintendo와 관계없습니다.
