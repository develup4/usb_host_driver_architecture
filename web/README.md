# 웹에서 실행하기

`implementation/`의 드라이버(`driver.elf`)를 브라우저 안에서 부팅하는 페이지입니다. 서버 코드 없이 정적 파일만으로 동작합니다.

- `usb.js`: 가상 OHCI 컨트롤러와 USB 장치들
- `machine.js`: v86(PC 에뮬레이터)에 컨트롤러를 달고 부팅
- `fat16.js`: 가상 USB 메모리의 내용물
- `design.js`: 구조설계서의 유스케이스, 모듈, 후보구조를 실제 실행과 짝지어 표시. `doc/`는 설계서 각 쪽의 이미지
- `v86.js`, `v86.wasm.txt`: [v86](https://github.com/copy/v86) d7a5364, BSD-2-Clause (라이선스 전문은 `v86.js` 맨 위)
- `driver.elf.txt`: `implementation/build/driver.elf`를 base64로 바꾼 것

로컬 실행: 이 폴더에서 `python3 -m http.server` 후 http://localhost:8000

드라이버를 고쳤다면: `make -C ../implementation && base64 -w0 ../implementation/build/driver.elf > driver.elf.txt`

배포: 이 폴더의 내용을 `gh-pages` 브랜치에 올리면 GitHub Pages가 제공합니다.
