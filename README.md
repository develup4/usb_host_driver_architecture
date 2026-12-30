# USB Host Driver Architecture

USB Host Driver의 구조설계서와, 그 설계를 실제로 동작하는 코드로 옮긴 드라이버입니다.

**[웹에서 바로 실행하기](https://develup4.github.io/usb_host_driver_architecture/)** · [구조설계서(PDF)](docs/usb_host_driver_architecture_final.pdf)

[![웹 데모](docs/images/web-demo.png)](https://develup4.github.io/usb_host_driver_architecture/)

웹 데모에서는 드라이버가 브라우저 안의 가상 PC에서 부팅됩니다. USB 장치를 꽂고 빼면 드라이버가 설계서의 어느 유스케이스 단계를 밟는지 볼 수 있고, 일부 후보구조는 채택안과 미채택안을 번갈아 실행해 비교할 수 있습니다.

## 디렉토리 구조

```
original/           2026-12-29까지의 원본 그대로 (고치지 않음, 아래 "원본 보관" 참고)
docs/          설계 자료
  usb_host_driver_architecture_final.pdf, .docx    최종 구조설계서
  drafts/      중간 제출본
  notes/       도메인 지식 정리, 후보 구조 엑셀, 전체 클래스 다이어그램(StarUML)
  requirement/ 요구사항 문서
  sequence/    시퀀스 다이어그램의 원본 텍스트
driver/        설계를 구현한 드라이버 (C++)
  src/         설계서의 5개 패키지와 같은 이름의 폴더로 구성
  test/        유스케이스 자동 테스트
web/           드라이버를 브라우저에서 부팅하는 웹 데모
```

## 직접 실행하기

Linux 또는 WSL에서 실행합니다. 준비물과 명령은 [driver/README.md](driver/README.md)에 있습니다.

```
cd driver
make run     # QEMU 창에서 실행
make test    # 자동 테스트 16개
```

웹 데모의 구성과 배포 방법은 [web/README.md](web/README.md)를 참고하세요.

## 설계

<img width="1177" alt="image" src="https://user-images.githubusercontent.com/8960704/223727563-9868bb3f-f562-448a-823d-c3a2ead368c1.png">

### 기본적인 기능
- USB 디바이스의 연결을 관리한다.
- USB 디바이스의 제어 및 데이터 전송을 관리한다.
- USB 디바이스의 전원을 관리한다.
- Mass Storage Class

<img width="1190" alt="image" src="https://user-images.githubusercontent.com/8960704/223727820-33afdcd2-5b06-4398-a19e-2bc85fc8347a.png">

### 품질 요구사항
- **성능:** 디바이스의 연결, 제어 등의 성능이 빠를수록 좋다.
- **변경 용이성 / 확장성:** 하드웨어 사양의 변경이 용이할수록, 다양한 클래스로의 확장이 용이할수록 좋다.

### 과제 환경에 대한 설정
- 어떤 기능 및 품질 측면에서 장점이 있는지 등 시스템의 동작 및 사업 환경은 각자 설정한다.
- 솔루션이 최적화된 것을 판단할 수 있는 품질 시나리오가 검토되어야 한다.
- 제약 사항의 변경에 대해서도 검토되어야 한다.

## 구현 결과

| 설계서의 요구 | 목표 | 결과 (QEMU) |
|---|---|---|
| NFR_01 디바이스 설정 시간 | 500 ms | 1개 약 228 ms, 5개를 꽂은 채 부팅하면 마지막 장치가 약 477 ms |
| NFR_02 부팅 후 첫 LED | 100 ms | 약 8 ms (드라이버 시작 시점부터) |
| QA_05 동시 연결 | 많을수록 좋음 | 127대 |

가상 하드웨어에서 잰 값이라 실물과는 다를 수 있습니다. 만들면서 설계를 바꾼 곳과 그 이유는 [driver/README.md](driver/README.md#만들면서-설계를-바꾼-곳)에 정리했습니다.

**아직 없는 것:** 요즘 PC에 쓰이는 xHCI 컨트롤러 지원, 등시성 전송(웹캠, 오디오), CA_26(인터페이스 분리). 그래서 실제 PC의 USB 드라이버로는 쓸 수 없습니다.

## 참고 URL
https://www.usb.org/defined-class-codes

## 원본 보관
[`original/`](original)은 2026년 12월 29일까지 손으로 작성한 코드와 README를 한 글자도 바꾸지 않고 보관한 곳입니다. 원래 README는 [`original/README.md`](original/README.md)에 있고, 같은 시점에 `original` 태그도 달려 있습니다. 이 폴더가 조금이라도 바뀌면 `Protect original` 검사(`.github/workflows/protect-original.yml`)가 실패하고, `CODEOWNERS`로 저장소 주인의 리뷰가 필요하게 해 두었습니다. 새로 고칠 것은 바깥 폴더에 만드세요.

## License
GPL license. 웹 데모에 포함된 [v86](https://github.com/copy/v86)은 BSD-2-Clause입니다.
