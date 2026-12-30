# USB Host Driver

[구조설계서](../docs/usb_host_driver_architecture_final.pdf)를 실제로 동작하는 코드로 옮긴 것입니다.
운영체제 없이 부팅해서 USB 컨트롤러(OHCI)의 레지스터를 직접 제어합니다. 실물 대신 QEMU 에뮬레이터의 가상 하드웨어에서 돌아갑니다.

![실행 화면](screenshot.png)

설치 없이 써보려면 [웹 데모](https://develup4.github.io/usb_host_driver_architecture/)를 여세요.

## 실행

```
# Linux 또는 WSL
sudo apt install g++ gcc-multilib make python3 qemu-system-x86 qemu-system-gui mtools dosfstools
make run      # 창이 뜨고 터미널에서 plug stick 1, cat 1 HELLO.TXT 등을 입력
make test     # 유스케이스 자동 테스트 16개 (약 2분)
```

`build/driver.elf`가 들어 있어서 빌드 없이 `python3 run.py`로도 실행할 수 있습니다(QEMU, mtools, dosfstools 필요).
Mac에서는 `brew install qemu mtools dosfstools` 뒤 `python3 run.py`를 쓰면 될 것으로 보이지만 확인하지 못했습니다.

## 문서와 코드

| 문서의 패키지 (4.1) | 폴더 | 내용 |
|---|---|---|
| External Interface | `src/external_interface` | HostControllerAdapter와 그 구현 OhciHostController, OperationSystemAdapter, LedControllerAdapter, FlashController |
| Resource Management | `src/resource_management` | ResourceObserver, ResourceNegotiator |
| Device Management | `src/device_management` | DeviceConfigurator, DeviceHashMap, DeviceHashSet, ClassPermission, UsbDevice |
| Transfer Management | `src/transfer_management` | StreamPipe, MessagePipe, TransferType, 메모리 풀들 |
| Scenario Management | `src/scenario_management` | SystemInitiator, MainThread |
| (문서 범위 밖) | `src/kernel`, `src/os` | 스레드와 인터럽트, 명령창과 USB 메모리/키보드 사용 코드 |

처음 읽는다면 `DeviceConfigurator::deviceConfigure()`를 권합니다. 문서 Figure 21의 연결 과정이 순서대로 들어 있습니다.

## 만들면서 설계를 바꾼 곳

| 설계 | 실제로 해보니 | 바꾼 것 |
|---|---|---|
| Known Device의 키는 VID+PID | 가상 키보드와 마우스의 VID/PID가 `0627:0001`로 같아서 마우스가 키보드로 인식됨 (명령창에서 `set vidpid 1`로 재현) | 장치 디스크립터 18바이트 전체를 해시 |
| Device HashMap의 키도 VID+PID | 같은 모델 USB 메모리 두 개는 키가 겹침 | 장치마다 유일한 주소를 키로 |
| 장치가 보내는 데이터를 큐에 쌓아두다가 읽기 요청 때 전달 | USB 장치는 물어보기 전엔 보내지 않음. USB 메모리에 미리 물어보면 준비 상태가 되지 못함 | 벌크는 요청이 있을 때만, 인터럽트 방식은 설계대로 미리 받음 |
| Device descriptor에서 USB Class 확인 | USB 메모리와 키보드는 이 값이 0이고, 실제 클래스는 인터페이스 쪽에 있음 | 인터페이스 디스크립터를 확인 |
| 가용 자원이 부족하면 협상된 만큼 공급 | USB 2.0에는 "조금만 주는" 협상이 없음 | 전부 수용하거나 거절 |
| (언급 없음) | 분리하거나 거부한 장치도 꽂혀 있으면 반납한 주소로 계속 대답함 | 해당 포트를 끔 |

## 측정값 (QEMU, 실물과 다를 수 있음)

| 요구 | 목표 | 결과 |
|---|---|---|
| NFR_02 부팅 후 첫 LED | 100 ms | 약 8 ms (드라이버 진입 시점부터) |
| NFR_01 장치 설정 | 500 ms | 1개 약 228 ms, 5개 동시에 꽂고 부팅하면 마지막 장치가 약 470 ms |
| QA_05 동시 연결 | 많을수록 | 127대 |
| QA_01 읽기 속도 | 빠를수록 | 한 번에 64바이트씩 62 KB/s, 4096바이트씩 약 3,550 KB/s |

- 설정 시간의 대부분은 USB 규격이 정한 대기(접점 안정 100 ms, 리셋 50 ms 등)입니다. 그래서 Known Device의 빠른 연결로 줄어든 시간은 몇 ms뿐이었습니다.
- 3,550 KB/s는 에뮬레이터라서 나온 값입니다. 실제 USB 1.1 Full Speed의 이론상 상한은 약 1,200 KB/s입니다.

## 아직 없는 것

- 실물 PC용 xHCI 구현. 요즘 PC는 대부분 xHCI를 쓰므로 `HostControllerAdapter`를 구현한 새 클래스가 필요합니다. xHCI는 주소를 하드웨어가 정하므로 주소 할당 쪽도 손봐야 합니다.
- Isochronous 전송(웹캠, 오디오), 복합 장치의 두 번째 이후 인터페이스
- UC_02의 "일정 시간 재연결을 기다림"
- LED는 화면의 네모로, Flash는 작은 가상 디스크로 대신했습니다.
