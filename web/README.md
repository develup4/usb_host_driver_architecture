# 웹 데모

[`driver/`](../driver)의 드라이버(`driver.elf`)를 브라우저 안에서 부팅하는 페이지입니다. 서버 코드 없이 정적 파일만으로 동작합니다.

**https://develup4.github.io/usb_host_driver_architecture/**

| 파일 | 역할 |
|---|---|
| `index.html` | 화면과 조작 |
| `design.js` | 구조설계서의 유스케이스, 모듈, 후보구조를 실제 실행과 짝지어 표시 |
| `usb.js` | 가상 OHCI 컨트롤러와 USB 장치들 |
| `machine.js` | PC 에뮬레이터에 USB 컨트롤러를 달고 드라이버를 부팅 |
| `fat16.js` | 가상 USB 메모리의 내용물 |
| `doc/` | 구조설계서 각 쪽의 이미지 |
| `driver.elf.txt` | `driver/build/driver.elf`를 base64로 바꾼 것 |
| `v86.js`, `v86.wasm.txt` | [v86](https://github.com/copy/v86) d7a5364, BSD-2-Clause (라이선스 전문은 `v86.js` 맨 위) |

## 로컬에서 보기

```
cd web && python3 -m http.server    # http://localhost:8000
```

## 배포

```
./web/deploy.sh
```

드라이버를 빌드해 `driver.elf.txt`를 갱신하고, 이 폴더를 `gh-pages` 브랜치에 올립니다. GitHub Pages가 그 브랜치를 자동으로 게시합니다.
