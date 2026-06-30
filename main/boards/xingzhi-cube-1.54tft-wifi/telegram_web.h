#pragma once
#include <esp_http_server.h>

/** Register GET /telegram and POST /api/telegram/config routes. */
void RegisterTelegramRoutes(httpd_handle_t server);

// ─── Inline HTML page ────────────────────────────────────────────────────────
static const char TELEGRAM_PAGE_HTML[] = R"HTML(
<!DOCTYPE html>
<html lang="vi">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>Telegram Config</title>
<style>
*{box-sizing:border-box;margin:0;padding:0;-webkit-tap-highlight-color:transparent}
body{font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,Arial,sans-serif;
  background:linear-gradient(135deg,#0088cc 0%,#005f8a 100%);
  min-height:100vh;padding:16px;display:flex;flex-direction:column;align-items:center}
h1{color:#fff;font-size:1.3rem;margin:16px 0 20px;text-align:center}
.icon{font-size:2.5rem;display:block;text-align:center;margin-top:8px}
.card{background:#fff;border-radius:16px;padding:20px;width:100%;max-width:420px;box-shadow:0 8px 32px rgba(0,0,0,.2)}
label{display:block;font-size:.8rem;font-weight:600;color:#555;margin-bottom:4px;margin-top:14px}
input{width:100%;padding:10px 12px;border:1.5px solid #ddd;border-radius:8px;font-size:.95rem;outline:none;transition:border .2s}
input:focus{border-color:#0088cc}
.hint{font-size:.75rem;color:#888;margin-top:4px}
.btn{display:block;width:100%;margin-top:20px;padding:12px;background:#0088cc;color:#fff;
  border:none;border-radius:10px;font-size:1rem;font-weight:600;cursor:pointer;transition:background .2s}
.btn:active{background:#006fa8}
.btn-test{background:#28a745;margin-top:10px}
.btn-test:active{background:#1e7e34}
#status{margin-top:14px;padding:10px 14px;border-radius:8px;font-size:.85rem;display:none;text-align:center}
.ok{background:#d4edda;color:#155724}.err{background:#f8d7da;color:#721c24}
</style>
</head>
<body>
<span class="icon">✈️</span>
<h1>Cấu hình Telegram</h1>
<div class="card">
  <label>Bot Token</label>
  <input id="token" type="text" placeholder="1234567890:AAEXXX..." autocomplete="off" autocorrect="off" spellcheck="false">
  <div class="hint">Lấy từ @BotFather trên Telegram</div>

  <label>Chat ID</label>
  <input id="chat_id" type="text" placeholder="5934613587" inputmode="numeric">
  <div class="hint">Nhắn /start cho @userinfobot để lấy ID của bạn</div>

  <button class="btn" onclick="save()">💾 Lưu cấu hình</button>
  <button class="btn btn-test" onclick="testSend()">📨 Gửi tin nhắn thử</button>
  <div id="status"></div>
</div>

<h1 style="margin-top:20px">📅 Hẹn giờ gửi tin</h1>
<div class="card">
  <label>Ngày gửi (cho "Một lần")</label>
  <input id="sched_date" type="date" autocomplete="off" style="margin-bottom:10px">
  <div class="hint">Bỏ trống = hôm nay. Chỉ dùng cho lặp lại "Một lần"</div>
  
  <label>Giờ gửi</label>
  <input id="sched_time" type="time" autocomplete="off">
  
  <label>Lặp lại</label>
  <select id="sched_repeat" style="width:100%;padding:10px;border:1.5px solid #ddd;border-radius:8px;font-size:.95rem;outline:none">
    <option value="once">Một lần</option>
    <option value="daily">Hàng ngày</option>
    <option value="weekday">Thứ 2-6</option>
    <option value="weekend">T7-CN</option>
  </select>
  
  <label style="margin-top:14px">Tin nhắn</label>
  <textarea id="sched_message" rows="3" placeholder="Nhập tin nhắn..." style="width:100%;padding:10px;border:1.5px solid #ddd;border-radius:8px;font-size:.95rem;outline:none;font-family:inherit;resize:vertical"></textarea>
  
  <button class="btn" onclick="addSchedule()">➕ Thêm hẹn giờ</button>
  
  <div id="schedule_list" style="margin-top:16px"></div>
</div>

<script>
async function loadConfig() {
  try {
    const r = await fetch('/api/telegram/config');
    const d = await r.json();
    if (d.token)   document.getElementById('token').value   = d.token;
    if (d.chat_id) document.getElementById('chat_id').value = d.chat_id;
  } catch(e) {}
}

function showStatus(msg, ok) {
  const el = document.getElementById('status');
  el.textContent = msg;
  el.className = ok ? 'ok' : 'err';
  el.style.display = 'block';
  setTimeout(() => el.style.display='none', 4000);
}

async function save() {
  const token   = document.getElementById('token').value.trim();
  const chat_id = document.getElementById('chat_id').value.trim();
  if (!token || !chat_id) { showStatus('Vui lòng điền đầy đủ thông tin', false); return; }
  try {
    const r = await fetch('/api/telegram/config', {
      method:'POST',
      headers:{'Content-Type':'application/json'},
      body: JSON.stringify({token, chat_id})
    });
    const d = await r.json();
    showStatus(d.message || (d.ok ? 'Đã lưu thành công ✓' : 'Lỗi'), d.ok);
  } catch(e) { showStatus('Lỗi kết nối: ' + e.message, false); }
}

async function testSend() {
  const token   = document.getElementById('token').value.trim();
  const chat_id = document.getElementById('chat_id').value.trim();
  if (!token || !chat_id) { showStatus('Hãy điền token và chat_id trước', false); return; }
  showStatus('Đang gửi...', true);
  try {
    const r = await fetch('/api/telegram/test', {
      method:'POST',
      headers:{'Content-Type':'application/json'},
      body: JSON.stringify({token, chat_id})
    });
    const d = await r.json();
    showStatus(d.message || (d.ok ? 'Gửi thành công ✓' : 'Thất bại'), d.ok);
  } catch(e) { showStatus('Lỗi: ' + e.message, false); }
}

loadConfig();

async function addSchedule() {
  const time = document.getElementById('sched_time').value;
  if (!time) { showStatus('Chọn giờ gửi', false); return; }
  
  const [hour, minute] = time.split(':').map(Number);
  const message = document.getElementById('sched_message').value.trim();
  const repeat = document.getElementById('sched_repeat').value;
  const dateInput = document.getElementById('sched_date').value;
  
  if (!message) { showStatus('Nhập tin nhắn', false); return; }
  
  // Parse date if provided (only for "once" repeat mode)
  let year = 0, month = 0, day = 0;
  if (dateInput && repeat === 'once') {
    const d = new Date(dateInput);
    year = d.getFullYear();
    month = d.getMonth() + 1;
    day = d.getDate();
  } else if (!dateInput && repeat === 'once') {
    // No date = today
    const now = new Date();
    year = now.getFullYear();
    month = now.getMonth() + 1;
    day = now.getDate();
  }
  
  try {
    const r = await fetch('/tg_schedule_add', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({hour, minute, message, repeat, year, month, day})
    });
    const d = await r.json();
    showStatus(d.ok ? 'Đã thêm hẹn giờ ✓' : (d.error || 'Lỗi'), d.ok);
    if (d.ok) {
      document.getElementById('sched_time').value = '';
      document.getElementById('sched_date').value = '';
      document.getElementById('sched_message').value = '';
      loadSchedules();
    }
  } catch(e) { showStatus('Lỗi: ' + e.message, false); }
}

async function loadSchedules() {
  try {
    const r = await fetch('/tg_schedule_list');
    const d = await r.json();
    const list = document.getElementById('schedule_list');
    if (!d.schedules || d.schedules.length === 0) {
      list.innerHTML = '<p style="color:#888;text-align:center;font-size:.85em">Chưa có hẹn giờ nào</p>';
      return;
    }
    
    list.innerHTML = d.schedules.map((s, i) => {
      let dateStr = '';
      if (s.year > 0 && s.month > 0 && s.day > 0) {
        dateStr = `<div style="margin-top:2px;font-size:.8em;color:#0088cc">📅 ${s.year}-${s.month.toString().padStart(2,'0')}-${s.day.toString().padStart(2,'0')}</div>`;
      }
      return `
      <div style="border:1px solid #ddd;padding:10px;margin-bottom:8px;border-radius:8px;background:#fafafa">
        <div style="display:flex;justify-content:space-between;align-items:center">
          <div style="flex:1">
            <div style="font-weight:600;color:#0088cc">🔔 ${s.hour.toString().padStart(2,'0')}:${s.minute.toString().padStart(2,'0')} <span style="color:#888;font-size:.85em;font-weight:400">(${s.repeat})</span></div>
            ${dateStr}
            <div style="margin-top:4px;font-size:.9em;color:#555">${s.message}</div>
          </div>
          <div style="display:flex;gap:4px">
            <button onclick="toggleSchedule(${i}, ${!s.enabled})" style="background:${s.enabled ? '#28a745' : '#6c757d'};color:#fff;border:none;padding:6px 10px;border-radius:6px;cursor:pointer;font-size:.85em">
              ${s.enabled ? '✓' : '✗'}
            </button>
            <button onclick="deleteSchedule(${i})" style="background:#dc3545;color:#fff;border:none;padding:6px 10px;border-radius:6px;cursor:pointer;font-size:.85em">
              🗑
            </button>
          </div>
        </div>
      </div>
    `}).join('');
  } catch(e) {}
}

async function toggleSchedule(idx, enabled) {
  try {
    await fetch(`/tg_schedule_toggle?idx=${idx}&enabled=${enabled ? 1 : 0}`);
    loadSchedules();
  } catch(e) {}
}

async function deleteSchedule(idx) {
  if (!confirm('Xóa hẹn giờ này?')) return;
  try {
    await fetch(`/tg_schedule_delete?idx=${idx}`);
    loadSchedules();
  } catch(e) {}
}

loadSchedules();
</script>
</body>
</html>
)HTML";
