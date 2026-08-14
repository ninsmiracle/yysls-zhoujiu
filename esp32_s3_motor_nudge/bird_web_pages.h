#pragma once

// Pages are embedded in the ESP32 firmware so the phone talks to the bird
// directly; no computer-side serial bridge is required after provisioning.

static const char PROVISION_PAGE[] PROGMEM = R"HTML(
<!doctype html>
<html lang="zh-CN">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>机械木鸟配网</title>
  <style>
    :root { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif; color: #252019; background: #f4eee3; }
    body { margin: 0; min-height: 100vh; display: grid; place-items: center; }
    main { width: min(430px, calc(100vw - 32px)); box-sizing: border-box; padding: 28px; border-radius: 24px; background: #fffdf9; box-shadow: 0 16px 46px #4a351d24; }
    h1 { margin: 0 0 8px; font-size: 28px; }
    p { line-height: 1.55; color: #675b4d; }
    label { display: grid; gap: 8px; margin-top: 18px; font-weight: 650; }
    input, select, button { box-sizing: border-box; width: 100%; border-radius: 13px; padding: 13px; font: inherit; }
    input, select { border: 1px solid #cbbba5; background: #fff; }
    button { margin-top: 24px; border: 0; background: #17633e; color: #fff; font-weight: 700; cursor: pointer; }
    button:disabled { opacity: .6; }
    .scan { display: grid; grid-template-columns: 1fr auto; gap: 8px; }
    .scan button { width: auto; margin: 0; white-space: nowrap; background: #76604a; }
    label.password-toggle { display: flex; align-items: center; gap: 8px; margin-top: 10px; font-size: 14px; font-weight: 500; color: #675b4d; }
    label.password-toggle input { width: auto; margin: 0; padding: 0; }
    #notice { min-height: 24px; margin: 18px 0 0; font-size: 14px; }
    code { padding: 2px 5px; border-radius: 5px; background: #eee4d4; }
  </style>
</head>
<body>
  <main>
    <h1>连接机械木鸟</h1>
    <p>你已连接临时网络 <code id="apName"></code>。填写 2.4 GHz Wi-Fi 信息；凭据只保存到木鸟设备中。</p>
    <form id="form">
      <label>附近 Wi-Fi
        <div class="scan"><select id="networks"><option>正在扫描…</option></select><button id="scan" type="button">刷新</button></div>
      </label>
      <label>Wi-Fi 名称（SSID）<input id="ssid" name="ssid" maxlength="32" autocomplete="off" required></label>
      <label>Wi-Fi 密码（开放网络可留空）<input id="password" name="password" type="password" maxlength="63" autocomplete="current-password"></label>
      <label class="password-toggle"><input id="showPassword" type="checkbox">显示刚输入的密码</label>
      <button id="submit" type="submit">保存并连接</button>
    </form>
    <p id="notice"></p>
  </main>
  <script>
    const apName = document.querySelector('#apName');
    const form = document.querySelector('#form');
    const button = document.querySelector('#submit');
    const scanButton = document.querySelector('#scan');
    const networks = document.querySelector('#networks');
    const ssid = document.querySelector('#ssid');
    const password = document.querySelector('#password');
    const showPassword = document.querySelector('#showPassword');
    const notice = document.querySelector('#notice');

    async function init() {
      const response = await fetch('/api/status', { cache: 'no-store' });
      const data = await response.json();
      apName.textContent = data.ap || 'WoodBird-Setup';
    }

    async function scanNetworks() {
      scanButton.disabled = true;
      networks.innerHTML = '<option>正在扫描附近 Wi-Fi…</option>';
      try {
        const response = await fetch('/api/networks', { cache: 'no-store' });
        const data = await response.json();
        if (!data.ok) throw new Error(data.message || '扫描失败');
        networks.innerHTML = '<option value="">选择一个 Wi-Fi（或在下方手动输入）</option>';
        data.networks.forEach((network) => {
          const option = document.createElement('option');
          option.value = network.ssid;
          option.textContent = `${network.ssid} (${network.rssi} dBm)`;
          networks.appendChild(option);
        });
        if (!data.networks.length) notice.textContent = '未扫描到网络；请确认附近有 2.4 GHz Wi-Fi，或手动输入 SSID。';
      } catch (error) {
        networks.innerHTML = '<option>扫描失败，请手动输入 SSID</option>';
        notice.textContent = `扫描错误：${error.message}`;
      } finally {
        scanButton.disabled = false;
      }
    }

    form.addEventListener('submit', async (event) => {
      event.preventDefault();
      button.disabled = true;
      notice.textContent = '正在保存并连接…';
      try {
        const response = await fetch('/api/provision', { method: 'POST', body: new FormData(form) });
        const data = await response.json();
        if (!data.ok) throw new Error(data.message || '配网失败');
        notice.textContent = '正在连接 Wi-Fi，请保持在此页面；设备会反馈成功或失败。';
        await watchConnection();
      } catch (error) {
        notice.textContent = `错误：${error.message}`;
        button.disabled = false;
      }
    });
    networks.addEventListener('change', () => { if (networks.value) ssid.value = networks.value; });
    showPassword.addEventListener('change', () => { password.type = showPassword.checked ? 'text' : 'password'; });
    scanButton.addEventListener('click', scanNetworks);
    init().then(scanNetworks).catch(() => { notice.textContent = '无法读取设备状态，请刷新页面。'; });

    async function watchConnection() {
      const deadline = Date.now() + 30000;
      while (Date.now() < deadline) {
        await new Promise((resolve) => setTimeout(resolve, 1500));
        try {
          const response = await fetch('/api/status', { cache: 'no-store' });
          const data = await response.json();
          if (data.mode === 'station') {
            notice.textContent = `已连接，局域网地址是 http://${data.ip}。此临时 AP 会在约两分钟后关闭。`;
            button.disabled = false;
            return;
          }
          if (data.mode === 'provisioning') {
            const detail = data.wifiReasonText ? ` 原因：${data.wifiReasonText}。` : '';
            notice.textContent = `设备未能加入该 Wi-Fi。请检查密码、2.4 GHz 频段和路由器安全设置后重试。${detail}`;
            button.disabled = false;
            return;
          }
        } catch (_) {
          // The device can briefly switch Wi-Fi modes while attempting a join.
        }
      }
      notice.textContent = '仍在等待连接结果；请刷新页面查看状态。';
      button.disabled = false;
    }
  </script>
</body>
</html>
)HTML";

static const char CONTROL_PAGE[] PROGMEM = R"HTML(
<!doctype html>
<html lang="zh-CN">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>机械木鸟控制</title>
  <style>
    :root { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif; color: #252019; background: #f4eee3; }
    body { margin: 0; min-height: 100vh; display: grid; place-items: center; }
    main { width: min(540px, calc(100vw - 28px)); box-sizing: border-box; padding: 24px; border-radius: 24px; background: #fffdf9; box-shadow: 0 16px 46px #4a351d24; }
    h1 { margin: 0; font-size: 28px; }
    h2 { margin: 26px 0 12px; font-size: 17px; }
    .sub, #notice { color: #675b4d; line-height: 1.55; }
    .grid { display: grid; grid-template-columns: repeat(3, 1fr); gap: 10px; }
    button { min-height: 48px; border: 0; border-radius: 13px; padding: 11px; font: inherit; font-weight: 700; color: #fff; background: #17633e; cursor: pointer; }
    button.secondary { color: #3b2d20; background: #eee4d4; }
    button.stop { background: #9f3028; }
    button:disabled { opacity: .55; }
    .servo { padding: 15px; border-radius: 15px; background: #f6efe4; }
    .servo + .servo { margin-top: 11px; }
    .servo label { display: flex; justify-content: space-between; font-weight: 700; }
    input[type="range"] { width: 100%; margin: 14px 0 3px; accent-color: #17633e; }
    .footer { margin-top: 22px; font-size: 13px; }
    code { padding: 2px 5px; border-radius: 5px; background: #eee4d4; }
  </style>
</head>
<body>
  <main>
    <h1>机械木鸟</h1>
    <p class="sub" id="network">正在读取设备状态…</p>

    <h2>同步扇翅</h2>
    <div class="grid">
      <button data-action="flap" data-scale="25">轻柔</button>
      <button data-action="flap" data-scale="50">正常</button>
      <button data-action="flap" data-scale="100">全幅</button>
    </div>

    <h2>分别调翼</h2>
    <div class="servo">
      <label for="servo1">D3 舵机 <output id="servo1Value">1500</output> µs</label>
      <input id="servo1" type="range" min="1000" max="2000" step="10" value="1500">
    </div>
    <div class="servo">
      <label for="servo2">D9 舵机 <output id="servo2Value">1500</output> µs</label>
      <input id="servo2" type="range" min="1000" max="2000" step="10" value="1500">
    </div>
    <div class="grid" style="margin-top: 12px; grid-template-columns: 1fr 1fr;">
      <button id="apply" class="secondary">应用位置</button>
      <button id="center" class="secondary">回到中位</button>
    </div>

    <button id="stop" class="stop" style="width: 100%; margin-top: 12px;">停止并释放舵机</button>
    <p id="notice"></p>
    <p class="footer">控制页只在同一局域网内可访问。重新配网：串口输入 <code>wifi reset</code>，设备会回到配网页。</p>
  </main>
  <script>
    const servo1 = document.querySelector('#servo1');
    const servo2 = document.querySelector('#servo2');
    const notice = document.querySelector('#notice');
    const network = document.querySelector('#network');
    const buttons = [...document.querySelectorAll('button')];

    function refreshLabels() {
      document.querySelector('#servo1Value').textContent = servo1.value;
      document.querySelector('#servo2Value').textContent = servo2.value;
    }
    servo1.addEventListener('input', refreshLabels);
    servo2.addEventListener('input', refreshLabels);

    async function post(action, extra = {}) {
      buttons.forEach((button) => { button.disabled = true; });
      notice.textContent = '正在发送…';
      try {
        const body = new URLSearchParams({ action, ...extra });
        const response = await fetch('/api/motion', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body });
        const data = await response.json();
        if (!data.ok) throw new Error(data.message || '设备拒绝了请求');
        notice.textContent = data.message || '已发送';
        await refreshStatus();
      } catch (error) {
        notice.textContent = `错误：${error.message}`;
      } finally {
        buttons.forEach((button) => { button.disabled = false; });
      }
    }

    async function refreshStatus() {
      const response = await fetch('/api/status', { cache: 'no-store' });
      const data = await response.json();
      network.textContent = `已连接 ${data.ip} · PWM ${data.pwm}`;
      if (Number.isFinite(data.servo1)) servo1.value = data.servo1;
      if (Number.isFinite(data.servo2)) servo2.value = data.servo2;
      refreshLabels();
    }

    document.querySelectorAll('[data-action="flap"]').forEach((button) => {
      button.addEventListener('click', () => post('flap', { scale: button.dataset.scale }));
    });
    document.querySelector('#apply').addEventListener('click', () => post('pulse', { servo1: servo1.value, servo2: servo2.value }));
    document.querySelector('#center').addEventListener('click', () => post('center'));
    document.querySelector('#stop').addEventListener('click', () => post('stop'));
    refreshStatus().catch((error) => { network.textContent = `无法读取状态：${error.message}`; });
  </script>
</body>
</html>
)HTML";
