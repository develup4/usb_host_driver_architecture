// 구조설계서의 내용(유스케이스, 모듈, 후보구조)과 드라이버가 실제로 밟은 단계를 짝짓는다.
// 단계 번호는 드라이버가 실행 중에 0xE9 포트로 직접 알려준 것이다(C++ 쪽 designStep 호출).
import { listFiles, putFile, removeFile } from "./fat16.js";

const OS = "Operation System Adapter", HC = "Host Controller Adapter", LED = "Led Controller Adapter", FLASH = "Flash Controller", PO = "Power Observer", BO = "Bandwidth Observer", RN = "Resource Negotiator",
  DC = "Device Configurator", MAP = "Device Hashmap", CP = "Class Permission", BL = "Device Blacklist", KD = "Known Device", SP = "Stream Pipe", MP = "Message Pipe", BP = "Buffer Pool", IRP = "IRP Descriptor Pool", TPP = "Transaction Payload Pool", SI = "System Initiator";
const PACKAGES = [["External Interface", [OS, HC, LED, FLASH]], ["Resource Management", [PO, BO, RN]], ["Device Management", [DC, MAP, CP, BL, KD]], ["Transfer Management", [SP, MP, BP, IRP, TPP]], ["Scenario Management", [SI]]];

// [단계 번호, 내용, 관여하는 모듈, 관련 후보구조]
const CASES = [
  ["03", "USB Device 연결", 11, [["1", "장치 연결을 통보받음", [HC, DC], [35]], ["2", "최소 전력(100mA) 공급", [MP, HC], []], ["3", "전력 공급 확인", [HC, MP], []], ["4", "통신할 주소 할당", [DC, MP], [11, 22]], ["5", "VID, PID 받기", [MP, DC], []], ["6", "전에 연결한 적 있는지 확인", [KD, BL, DC], [9, 13, 15]], ["6-1", "처음 보는 장치면 디스크립터 요청", [MP, HC], [10]], ["6-2", "디스크립터 받기", [MP, DC], []], ["6-3", "USB Class가 허용되는지 확인", [CP], [19]], ["7", "자원이 충분한지 확인하고 협상", [RN, PO, BO], [28, 30]], ["8", "협상된 전력 공급", [MP, HC], []], ["9", "해당 위치의 LED 점등", [LED], [34]], ["10", "Stream Pipe 개설", [SP, BP], [5, 7, 27]], ["11", "처음이면 Known Device로 저장", [KD, FLASH], [15]], ["12", "OS에 개설을 통보", [OS, MAP], [32, 38]], ["x1", "추가 동작 1. 수용할 수 없음을 OS에 통보", [CP, OS], [19]], ["x2", "추가 동작 2. 허브 아래 장치라 LED 생략", [LED], []]]],
  ["04", "연결 해제 요청", 12, [["1", "OS가 특정 장치의 해제를 요청", [OS], [32]], ["2", "장치에 연결 해제 요청", [DC, MP], [22]], ["3", "Stream Pipe 해제", [SP, BP], [7]], ["4", "LED 매핑 해제와 소등", [LED], [34]], ["5", "장치 정보 삭제", [MAP], [38]], ["x2", "추가 동작 2. 허브 아래 장치라 LED 생략", [LED], []]]],
  ["05", "갑작스러운 연결 해제", 13, [["1", "장치가 빠졌음을 통보받음", [HC, DC], [35]], ["2", "OS에 해제를 통보", [OS], [32]], ["3", "OS가 남은 데이터를 읽고 해제 요청", [OS, SP], [3]], ["4", "Stream Pipe 해제", [SP, BP], [7]], ["5", "LED 매핑 해제와 소등", [LED], [34]], ["6", "장치 정보 삭제", [MAP], [38]], ["x1", "추가 동작 1. 허브 아래 장치라 LED 생략", [LED], []]]],
  ["07", "Host로 데이터 전송", 14, [["1", "OS가 장치의 데이터 읽기를 요청", [OS, SP], [3, 23]], ["2", "받은 Transaction들을 IRP로 묶어 응답", [SP, TPP, HC], [3, 5]], ["3", "LED 점멸 해제", [LED], [34]], ["4", "상태를 SUSPEND로 변경", [SP], [25]]]],
  ["08", "USB Device로 데이터 전송", 15, [["1", "OS가 IRP를 전송", [OS, IRP], [1, 23]], ["2", "상태를 WRITING으로 변경", [SP], [25]], ["3", "IRP를 Transaction으로 나눠 전송", [SP, HC, LED], [1, 5]], ["4", "LED 점멸 해제", [LED], [34]], ["5", "상태를 SUSPEND로 변경", [SP], [25]]]],
  ["06", "장치 정보 요청", 14, [["1", "OS가 장치 정보를 요청", [OS], [32]], ["2", "연결된 장치 정보 수집", [MAP], [38]], ["3", "모은 정보를 OS에 전달", [OS], []]]],
  ["01", "시스템 시작", 10, [["1", "OS가 시작을 통보", [OS, SI], [18]], ["2", "Message Pipe 구성", [MP], [22]], ["3", "OS에 허용 Class 목록 요청", [OS], [19, 32]], ["4", "OS가 목록을 전달", [OS], []], ["5", "허용 Class 저장", [CP], [19]], ["6", "LED 3초간 점멸", [LED], [34]], ["7", "10ms마다 가용 자원 요청 시작", [PO, BO], [28, 30]], ["8", "가용 자원 정보 전달", [HC], [35]], ["9", "가용 자원 정보 저장", [PO, BO], [28]]]],
  ["02", "시스템 종료", 10, [["1", "OS가 종료를 통보", [OS, SI], [18]], ["2", "모든 장치에 해제 통보, Stream Pipe 제거", [DC, SP, MAP], [18]], ["3", "Message Pipe 제거", [MP], [22]], ["4", "모든 LED 소등", [LED], [34]], ["5", "가용 자원 수집 중단", [PO, BO], [30]]]],
];

// 상태: same 설계 그대로, changed 만들면서 바꿈, part 일부만
const kb = n => (n / 1024).toLocaleString(undefined, { maximumFractionDigits: 1 }) + " KB";
const DECISIONS = [
  ["QA_01 데이터 전송 속도", [
    ["쓰기 데이터의 메모리", 102, [[1, "IRP 주소를 그대로 사용", 1, 71], [2, "메모리 Pool에 복사", 0, 73]], "same", "Transaction이 원본 메모리를 직접 가리켜요. 하드웨어도 그 주소를 그대로 읽어가요.", f => f.W && `지금까지 ${kb(f.W)}를 쓰면서 드라이버가 복사한 양은 ${kb(f.copied)}`, "write"],
    ["읽기 데이터의 메모리", 103, [[3, "조각을 큐에 쌓았다가 한 번에 묶기", 1, 75], [4, "받을 때마다 이어 붙이기", 0, 77]], "changed", "키보드 같은 인터럽트 방식은 설계대로 미리 받아 쌓아요. USB 메모리는 물어봐야 대답하는 장치라, OS가 요청했을 때만 받아와서 묶도록 바꿨어요.", f => f.D && `최근 읽기: ${f.D[1]}조각을 ${f.D[0].toLocaleString()} 바이트 하나로 묶음`],
    ["전송의 병렬성", 104, [[5, "Stream Pipe마다 쓰레드 할당", 1, 78], [6, "하나의 쓰레드로 비동기 처리", 0, 79]], "same", "파이프마다 스레드가 붙고, 인터럽트가 벌크보다 우선순위가 높아요. 스레드는 미리 만들어 둔 Pool에서 빌려와요.", f => f.P != null && `지금 파이프 스레드 ${f.P}개`],
  ]],
  ["NFR_01 디바이스 설정 시간", [
    ["파이프의 버퍼 구조", 105, [[7, "버퍼 Pool로 즉시 개설", 1, 81], [8, "거대한 공간에 경계를 부여", 0, 81]], "same", "버퍼 128벌을 미리 만들어 두고 꽂을 때 빌려주고 뽑을 때 돌려받아요.", f => f.P != null && `지금 빌려준 버퍼 ${f.P}벌 / 128벌`],
    ["디바이스 식별 구조", 106, [[9, "Known Device는 Fast Track", 1, 82], [10, "항상 디스크립터 확인", 0, 83]], "same", "다시 꽂으면 6-1부터 6-3까지 건너뛰어요. 다만 설정 시간 대부분은 USB 규격이 정한 대기라서, 줄어드는 시간은 몇 ms예요.", null, "track"],
    ["주소 할당 방식", 106, [[11, "라운드 로빈", 1, 83], [12, "빈 주소 List", 0, 83]], "same", "주소가 비어도 포인터는 계속 앞으로 가고, 127 다음에 1로 돌아와요.", f => f.A && `마지막으로 준 주소 ${f.A}번`, "address"],
    ["Known Device 보관 구조", 107, [[13, "Hash", 1, 84], [14, "List", 0, 84]], "changed", "Hash는 채택안 그대로지만 키를 바꿨어요. 설계의 VID+PID만으로는 번호가 같은 다른 장치를 구분하지 못해요.", f => f.H && `마지막 장치의 키 ${f.H}…`, "key"],
  ]],
  ["NFR_02 시스템 부팅 시간", [
    ["Flash를 읽는 시점", 107, [[15, "부팅 때 미리 읽기", 1, 85], [16, "필요할 때 접근", 0, 86]], "same", "별도 스레드가 부팅과 나란히 읽어요. 다 읽기 전에 꽂힌 장치는 차단 목록을 확인할 수 있게 잠깐 기다려요."],
    ["부팅 시나리오의 주체", 108, [[18, "초기화 전담 모듈", 1, 87], [17, "모든 모듈에 일괄 명령", 0, 86]], "same", "System Initiator가 순서를 쥐고 있어요. 그래서 LED 점멸(6번)을 맨 앞으로 옮기는 일도 한 곳만 고치면 됐어요."],
  ]],
  ["QA_02 지원 가능한 USB Class 확장", [["허용 클래스 취득", 108, [[19, "OS에서 받아 비트맵으로 저장", 1, 88], [20, "모두 허용하고 거부되면 제외", 0, 89]], "changed", "비트맵은 설계 그대로예요. 다만 Class는 Device descriptor가 아니라 인터페이스 쪽에 적혀 있어서 거기를 읽어요.", null, "class"]]],
  ["QA_03 전송 방식 변경", [["제어 신호의 전송 구조", 109, [[22, "Default Pipe를 별도 모듈로", 1, 91], [21, "Pipe 상속 구조로", 0, 90]], "same", "Message Pipe가 스레드 하나로 제어 요청을 순서대로 처리해요. 파일을 복사하는 중에도 새 장치를 알아볼 수 있어요."]]],
  ["QA_04 USB 지원 버전 확장", [
    ["읽기와 쓰기 버퍼", 109, [[23, "버퍼 분리", 1, 92], [24, "버퍼 하나로 공유", 0, 93]], "same", "버퍼는 나눴고, 스레드는 설계의 Deployment View처럼 파이프마다 하나예요."],
    ["Stream Pipe 추상화", 110, [[25, "State Pattern", 1, 94], [26, "ISP를 지키는 인터페이스", 1, 94], [27, "전송 방법의 다형성", 1, 95]], "part", "다형성(27)은 벌크와 인터럽트에 적용했어요. 상태(25)는 클래스 대신 값으로 관리하고, 인터페이스 분리(26)와 등시성 전송은 아직 없어요."],
  ]],
  ["QA_05 동시에 연결 가능한 수", [
    ["리소스 할당", 110, [[28, "Resource Observer", 1, 96], [29, "최대치만 파악하고 Best Effort", 0, 96]], "changed", "감시 스레드는 있지만, 컨트롤러가 남은 전력을 알려주지 않아서 드라이버가 장부로 계산해요. 모자라면 깎아 주지 않고 거절해요.", f => f.R && `최근 장치의 요구: 전력 ${f.R[0]} mA, 대역폭 1ms당 ${f.R[1]}비트`],
    ["리소스 확인 주기", 111, [[30, "Watchdog 주기 확인", 1, 96], [31, "이벤트마다 확인", 0, 97]], "same", "전력과 대역폭 스레드가 각각 10ms마다 확인해요."],
  ]],
  ["QA_06 외부 모듈 교환", [
    ["OS와의 인터페이스", 111, [[32, "유니폼한 인터페이스", 1, 97], [33, "운영체제별 인터페이스", 0, 98]], "same", "OS가 구현할 함수 5개만 정해 뒀어요."],
    ["하드웨어 어댑터", 112, [[34, "LED 어댑터", 1, 98], [35, "Host Controller 어댑터", 1, 98]], "same", "같은 드라이버 파일이 PC의 QEMU와 이 웹페이지의 가상 컨트롤러 양쪽에서 수정 없이 돌아가요."],
  ]],
  ["QA_07 디바이스 정보 조회 시간", [["디바이스 정보 저장", 112, [[38, "고유 아이디로 해시", 1, 100], [36, "트리", 0, 99], [37, "리스트", 0, 100], [39, "구조체 배열", 0, 101]], "changed", "해시는 그대로, 고유 아이디는 VID+PID 대신 주소예요. 같은 모델 두 개를 꽂아도 겹치지 않아요. 순회용 목록은 설계서 F3.2의 제안대로 넣었어요."]]],
];
const STATUS = { same: "설계 그대로", changed: "바꿔서 구현", part: "일부 구현" };

const el = (tag, text, cls) => { const e = document.createElement(tag); if (text != null) e.textContent = text; if (cls) e.className = cls; return e; };
const $ = id => document.getElementById(id), wait = ms => new Promise(r => setTimeout(r, ms));

export function createDesign(api) {
  const facts = { W: 0, copied: 0 }, last = {}, active = {}, boxes = {}, chips = {}, live = [], playlist = []; let open = null, view = null, shown = 0, idle = 0, writes = [];

  // ---- 설계서 원본 페이지
  let page = 10;
  const showPage = n => { page = Math.max(0, Math.min(116, n)); $("docimg").src = `./doc/p${page}.webp`; $("docimg").alt = `구조설계서 ${page}쪽`; $("docno").textContent = `구조설계서 ${page}쪽`; if (!$("doc").open) $("doc").showModal(); $("doc").scrollTop = 0; };
  $("docprev").onclick = () => showPage(page - 1); $("docnext").onclick = () => showPage(page + 1); $("docclose").onclick = () => $("doc").close();
  $("doc").onclick = e => { if (e.target === $("doc")) $("doc").close(); };
  const pageLink = (n, text) => { const b = el("button", text || `설계서 ${n}쪽`, "pg"); b.type = "button"; b.onclick = () => showPage(n); return b; };
  const caLink = n => { const b = el("button", "CA_" + String(n).padStart(2, "0"), "ca"); b.type = "button"; b.onclick = () => { const t = $("ca" + n); t.scrollIntoView({ block: "center", behavior: "smooth" }); flash(t); }; return b; };
  const flash = t => { t.classList.add("hit"); setTimeout(() => t.classList.remove("hit"), 1600); };

  // ---- 모듈 그림 (Figure 24)
  $("mods").replaceChildren(...PACKAGES.map(([name, list]) => { const g = el("div", null, "pk"); g.append(el("b", name)); const r = el("div"); for (const m of list) r.append(boxes[m] = el("span", m)); g.append(r); return g; }));
  $("modpg").append(pageLink(37, "모듈 그림 원본 37쪽"));

  // ---- 유스케이스 탭과 단계
  $("ucs").replaceChildren(...CASES.map(([id, title]) => { const b = el("button", `UC_${id} ${title}`); b.id = "uc" + id; b.type = "button"; b.onclick = () => { playlist.length = 0; view = last[id] || null; shown = view ? view.steps.length : 0; draw(id); }; return b; }));
  function draw(id) {
    open = id; const [, title, pg, steps] = CASES.find(c => c[0] === id);
    for (const c of CASES) $("uc" + c[0]).setAttribute("aria-pressed", c[0] === id);
    const tab = $("uc" + id), bar = $("ucs"); bar.scrollLeft = tab.offsetLeft - bar.offsetLeft - 12;
    $("uctitle").replaceChildren(`UC_${id} ${title} `, pageLink(pg));
    $("steps").replaceChildren(...steps.map(([no, text, , cas]) => { const li = el("li"); li.id = "st" + no; const p = el("p"); p.append(el("i", no[0] === "x" ? "+" : no), el("span", text), el("time")); li.append(p); if (cas.length) { const d = el("div"); d.append(...cas.map(caLink)); li.append(d); } return li; }));
    $("replay").disabled = !last[id]; paint(true);
  }
  function paint(still) {
    const def = CASES.find(c => c[0] === open)[3], done = view ? view.steps.slice(0, shown) : [], now = done.at(-1);
    for (const [no] of def) {
      const s = done.find(x => x.no === no), li = $("st" + no); li.className = s ? (s === now && !still ? "now" : "done") : no[0] === "x" ? "extra" : view && !still && shown < view.steps.length ? "" : view ? "skip" : "";
      li.querySelector("time").textContent = s ? `${((s.us - view.steps[0].us) / 1000).toFixed(1)} ms` : li.className === "skip" ? "건너뜀" : "";
    }
    const used = new Set(done.flatMap(s => def.find(d => d[0] === s.no)?.[2] || [])), act = now && !still ? def.find(d => d[0] === now.no)?.[2] || [] : [];
    for (const m in boxes) boxes[m].className = act.includes(m) ? "now" : used.has(m) ? "done" : "";
    $("ucnote").textContent = !view ? "아직 실행된 적이 없어요. 장치를 꽂거나 명령을 보내면 채워져요." : `${view.who ? view.who + " " : ""}실제 실행 기록이에요. 시간은 1번 신호부터 잰 값이고, 화면은 보기 쉽게 천천히 넘겨요.`;
  }
  $("replay").onclick = () => { if (last[open]) { playlist.length = 0; view = last[open]; shown = 0; paint(); } };
  setInterval(() => {
    if (view && shown < view.steps.length) { shown = Math.min(view.steps.length, shown + (playlist.length ? 3 : 1)); idle = 0; paint(); $("st" + view.steps[shown - 1].no) && keepVisible($("st" + view.steps[shown - 1].no)); if (shown === view.steps.length) idle = 0; return; }
    if (view && idle++ === 4) paint(true);
    if (playlist.length && (!view || idle > 2)) { view = playlist.shift(); shown = 0; idle = 0; draw(view.id); }
    for (const [node, fn] of live) { const t = fn(facts); if (t && node.textContent !== t) node.textContent = t; }
  }, 260);
  const keepVisible = li => { const box = $("steps"), a = li.offsetTop - box.offsetTop; if (a < box.scrollTop || a + li.offsetHeight > box.scrollTop + box.clientHeight) box.scrollTop = a - 40; };

  // ---- 드라이버가 보내온 신호
  function signal(line) {
    const p = line.split(" "), n = p.slice(1).map(Number);
    if (p[0] === "S") {
      const [, id, no, us] = p;
      if (no === "1") { last[id] = { id, steps: [], who: id === "03" || id === "05" ? api.who() : "" }; if (id === open) $("replay").disabled = false; if (follow(id)) playlist.splice(0, 9, last[id]); active[id] = true; }
      // 종료나 허브 정리처럼 1번 없이 내부에서 일부 단계만 빌려 쓴 경우는 그 유스케이스로 치지 않는다
      if (!active[id]) return; const run = last[id]; if (no === CASES.find(c => c[0] === id)[3].filter(x => x[0][0] !== "x").at(-1)[0] || (id === "03" && no === "x1")) active[id] = false;
      if (!run.steps.some(s => s.no === no)) run.steps.push({ no, us: +us });
    } else if (p[0] === "A") facts.A = n[0]; else if (p[0] === "H") facts.H = p[1]; else if (p[0] === "P") facts.P = n[0]; else if (p[0] === "R") facts.R = n; else if (p[0] === "D") facts.D = n;
    else if (p[0] === "W") { facts.W += n[0]; facts.copied += n[1]; writes.push(n); if (writes.length > 5000) writes = []; }
  }
  // 읽기와 쓰기는 드라이버가 스스로도 자주 하므로, 사람이 파일 명령을 내렸을 때만 화면을 넘긴다
  let wanted = {};
  const follow = id => { if (id !== "07" && id !== "08") return !api.quiet(); if (!wanted[id]) return false; wanted[id] = false; return true; };
  const fileCommand = line => { if (/^(cat|bench|ls)/.test(line)) wanted = { "07": true }; if (/^(write|copy)/.test(line)) wanted = { "08": true }; };

  // ---- 채택안과 미채택안을 번갈아 실행
  const option = async (name, on) => { api.run(`set ${name} ${on ? 1 : 0}`, true); await wait(120); };
  const temp = async (kind) => { const d = api.plug(kind); if (!d) throw new Error("빈 포트가 필요해요. 장치를 하나 뽑고 다시 눌러주세요."); if (!await api.until(() => d.ready || d.rejected)) throw new Error("장치가 응답하지 않았어요."); return d; };
  const away = async d => { api.unplug(d); await wait(350); };
  const EXPERIMENTS = {
    write: ["ca02", ["CA_01", "CA_02"], async () => {
      const s = await api.ensure("stick"); if (!s) throw new Error("USB 메모리를 꽂을 자리가 필요해요."); await wait(300);
      if (!listFiles(s.image).some(f => f.name === "SAMPLE.BIN") && !putFile(s.image, "SAMPLE.BIN", new Uint8Array(256 << 10).fill(7))) throw new Error("USB 메모리에 공간이 부족해요.");
      removeFile(s.image, "RESULT.BIN"); writes = []; api.run(`copy ${s.address} SAMPLE.BIN RESULT.BIN`, true);
      if (!await api.until(() => listFiles(s.image).some(f => f.name === "RESULT.BIN"), 15000)) throw new Error("복사가 끝나지 않았어요."); await wait(100);
      const big = writes.filter(w => w[0] > 512), sum = i => big.reduce((a, w) => a + w[i], 0); removeFile(s.image, "RESULT.BIN");
      return `파일 256 KB와 파일 목록까지 ${kb(sum(0))} 전송에 ${(sum(3) / 1000).toFixed(0)} ms. 드라이버가 복사한 양 ${kb(sum(1))}${sum(1) ? `, 복사에 쓴 시간 ${(sum(2) / 1000).toFixed(2)} ms` : ""}`; },
      "전송 시간은 USB 선의 속도가 정해서 거의 같아요. CA_01이 아끼는 것은 CPU와 메모리예요."],
    track: ["ca10", ["CA_09", "CA_10"], async () => { let d = await temp("stick"); await away(d); d = await temp("stick"); const r = `${d.ready} ms, 장치에 보낸 요청 ${d.asked}번`; await away(d); return r; }, "요청 수는 확실히 줄지만, 시간은 규격상 기다려야 하는 100ms와 50ms가 대부분이에요."],
    address: ["ca12", ["CA_11", "CA_12"], async () => { const a = []; for (let i = 0; i < 3; i++) { const d = await temp("kbd"); a.push(d.address); await away(d); } return `세 번 꽂았을 때 받은 주소 ${a.join(" → ")}`; }, "라운드 로빈은 방금 뽑힌 장치의 주소를 바로 재사용하지 않아서, 늦게 도착한 요청이 엉뚱한 장치로 갈 위험이 적어요."],
    key: ["vidpid", ["디스크립터 전체", "설계 원안 VID+PID"], async () => { const k = await temp("kbd"), m = await temp("mouse"); const r = `마우스를 꽂았더니 "${m.seenAs}"로 인식`; await away(m); await away(k); return r; }, "이 키보드와 마우스는 VID, PID가 같아요. 원안에서는 마우스가 전에 본 키보드로 처리돼요."],
    class: ["ca20", ["CA_19", "CA_20"], async on => { const d = await temp("card"); await wait(200); const r = on ? `요청 ${d.requests}번을 주고받아 연결까지 끝낸 뒤 내보냄` : `요청 ${d.requests}번 만에 연결 전에 거절`; await away(d); return r; }, "CA_20도 한 번 거부된 뒤에는 기록이 남아 연결 전에 막아요. 다시 켜면 기록이 지워져요."],
  };
  let running = false;
  function experiment(key) {
    const [name, labels, fn, lesson] = EXPERIMENTS[key], box = el("div", null, "ab"), b = el("button", "두 방식 직접 비교"), out = el("dl"); b.type = "button"; b.id = "ab-" + key; box.append(b, out);
    b.onclick = async () => {
      if (running || api.busy()) return; running = true; api.lock(true); b.disabled = true; b.textContent = "실행하는 중"; out.replaceChildren();
      try { for (const on of [false, true]) { await option(name, on); const r = await fn(on); out.append(el("dt", labels[+on]), el("dd", r)); } out.append(el("dd", lesson, "ls")); }
      catch (e) { out.replaceChildren(el("dd", e.message, "ls")); }
      await option(name, false); running = false; api.lock(false); b.disabled = false; b.textContent = "다시 비교";
    };
    return box;
  }

  // ---- 후보구조 목록
  $("decs").replaceChildren(...DECISIONS.map(([qa, rows]) => { const s = el("section"); s.append(el("h3", qa)); for (const [topic, evalPage, cands, st, note, fact, exp] of rows) {
    const a = el("article"), h = el("h4", topic); h.append(el("small", STATUS[st], st)); const ul = el("ul");
    for (const [n, name, on, pg] of cands) { const li = el("li", null, on ? "on" : ""); li.id = "ca" + n; li.append(el("b", "CA_" + String(n).padStart(2, "0")), el("span", name), el("em", on ? "채택" : "미채택"), pageLink(pg, pg + "쪽")); ul.append(li); }
    a.append(h, ul, el("p", note)); if (fact) { const f = el("p", "", "live"); a.append(f); live.push([f, fact]); } if (exp) a.append(experiment(exp)); const foot = pageLink(evalPage, `평가 근거 ${evalPage}쪽`); a.append(foot); s.append(a); } return s; }));
  draw("03");
  return { signal, fileCommand, reset() { for (const k in last) delete last[k]; Object.assign(facts, { W: 0, copied: 0, A: 0, H: "", P: null, R: null, D: null }); for (const [n] of live) n.textContent = ""; playlist.length = 0; view = null; shown = 0; draw(open); } };
}
