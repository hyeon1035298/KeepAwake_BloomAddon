# 커피 (Bloom 애드온)

[English](README.md)

[Bloom](https://github.com/hyeon1035298/Bloom) 런처용 애드온으로, Windows 11 작업표시줄에서 PC가 잠들지 않게 켜 둡니다. 작업표시줄의 커피잔을 오른쪽 클릭하면 PC가 깨어 있고, 다시 오른쪽 클릭하면 잠들 수 있습니다. 켜져 있는 동안 잔이 Bloom에서 고른 강조색으로 채워집니다.

- 잔을 오른쪽 클릭해 바로 켜고 끄기
- 클릭하면 작은 창: 끌 때까지, 30분, 1시간, 2시간, 직접 입력한 분
- 화면도 켜 두기, 또는 시스템만 깨우고 화면은 평소처럼 꺼지게 두기
- 남은 시간과 꺼지는 시각은 창에, 남은 시간은 잔의 툴팁에도 보입니다
- 파일 탐색기가 다시 시작되어도 켜 둔 상태가 그대로 이어집니다

[PillTaskbar](https://github.com/hyeon1035298/PillTaskbar_BloomAddon)의 독립형 작업표시줄에서는 아이콘이 시계 옆에 놓입니다. Windows 작업표시줄과 PillTaskbar 호환 모드에서는 시계 옆 알림 영역에 저절로 나옵니다. 숨겨진 아이콘 안으로 옮겨 두면 업데이트한 뒤에도 그대로 숨어 있습니다. PillTaskbar를 켜 두지 않아도 됩니다. 모니터 밝기 조정과 메모리 정리 애드온도 켜 두면 아이콘이 독립형 작업표시줄 시계 옆에 나란히 놓이고, 창은 한 번에 하나만 열립니다. 화면을 켜 두는 동안에는 모니터 밝기 조정이 사용하지 않을 때 화면을 어둡게 하지 않습니다.

## 작동 방식

애드온은 별도 프로그램으로 실행되어 파일 탐색기에 코드를 넣지 않습니다. Bloom이 PillTaskbar의 작은 호스트 프로그램을 실행하면 호스트가 애드온을 켜고 계속 지켜봅니다.

프로그램은 자체 스레드 하나에서 `SetThreadExecutionState`(`ES_CONTINUOUS | ES_SYSTEM_REQUIRED`, 화면도 켜 둘 때는 `ES_DISPLAY_REQUIRED` 포함)를 호출합니다. Windows는 이 요청을 호출한 스레드가 살아 있는 동안만 유지하므로, 애드온을 끄거나 Bloom을 닫으면 PC가 다시 잠들 수 있습니다. 켜 둔 상태는 `%LOCALAPPDATA%\Bloom\addons\keep-awake\awake.json`에 저장하며, 프로그램이 예기치 않게 끝났다가 다시 켜지면 남은 시간만큼 이어 갑니다.

## 필요한 것

- Windows 11, 64비트
- Bloom 2.0.0 이상

## 설치

1. [Releases](https://github.com/hyeon1035298/KeepAwake_BloomAddon/releases)에서 `KeepAwake_BloomAddon-<버전>.zip`을 받습니다.
2. `%LOCALAPPDATA%\Bloom\user-addons\keep-awake\`에 풉니다. 폴더 이름은 `keep-awake`여야 합니다.
3. Bloom을 다시 시작하고 설정 › 애드온에서 "커피"를 켭니다.

Bloom은 애드온을 시작하기 전에 모든 파일을 `addon.json`의 SHA-256과 대조합니다. 지우려면 애드온을 끄고 폴더를 지우면 됩니다.

## 설정

Bloom의 설정 › 애드온 › 커피:

- **깨우기 방식**: 화면도 켜 두기(기본) 또는 시스템만 깨우기. 켜져 있는 동안 바꾸면 바로 적용됩니다.
- **기본 시간**: 잔을 오른쪽 클릭해 켤 때의 시간. 끌 때까지(기본), 30분, 1시간, 2시간, 직접 입력.
- **직접 입력 시간(분)**: 기본 시간이 직접 입력일 때의 분(처음 45). 창의 직접 입력 칸도 이 값에서 시작합니다.

창에서 고른 것은 그때 켠 한 번에만 쓰이고, 다음 오른쪽 클릭은 다시 이 설정에서 시작합니다. 라이트와 다크는 Bloom의 설정을, 창의 모양은 Bloom의 테마(기본, 글래스)를, 창의 유리는 Bloom의 유리 효과를, 잔과 스위치의 색은 Bloom의 강조색(Bloom 설정에서 읽음, Bloom이 없으면 Windows 강조색)을 따릅니다.

## 소스에서 빌드

`x86_64-w64-mingw32`를 대상으로 하는 clang(llvm-mingw나 Windhawk에 딸린 컴파일러), Python 3, Git Bash 같은 bash 셸이 필요합니다. PillTaskbar의 애드온 도구로 빌드하므로 두 저장소를 나란히 받습니다.

```
git clone https://github.com/hyeon1035298/KeepAwake_BloomAddon
git clone https://github.com/hyeon1035298/PillTaskbar_BloomAddon
cd KeepAwake_BloomAddon
export CXX=/path/to/llvm-mingw/bin/clang++.exe   # 없으면 Windhawk의 컴파일러
bash build.sh
```

PillTaskbar_BloomAddon을 다른 곳에 받았다면 `PILL_ROOT`로 가리킵니다. llvm-mingw에는 C++/WinRT 헤더가 없으므로, 워크플로처럼 Windows SDK의 `cppwinrt.exe`가 만든 폴더를 `CPPWINRT_INCLUDE`로 지정합니다. 결과는 `build/addon`에 생깁니다.

`.github/workflows/build.yml`은 푸시마다 `PILL_REF`에 고정한 PillTaskbar_BloomAddon 커밋으로 빌드합니다. `v*` 태그는 zip, 그 SHA-256, 두 저장소의 커밋을 적은 `SOURCE.txt`를 릴리스로 올립니다.

## 라이선스

이 애드온은 GNU General Public License 버전 3(3 한정)의 자유 소프트웨어입니다. `LICENSE`를 보십시오.

런타임과 호스트에는 MinHook(BSD-2-Clause)과 Zydis(MIT)가 들어 있습니다. 출처와 라이선스 전문은 `THIRD_PARTY.md`와 릴리스 zip의 `THIRD_PARTY_NOTICES.txt`에 있습니다.

이 프로그램에는 보증이 없으므로 본인 책임 아래 쓰세요. Windows는 Microsoft의 상표이며, 이 프로젝트는 Microsoft, Raycast, 다른 화면 깨우기 도구 제작자와 관계가 없습니다.
