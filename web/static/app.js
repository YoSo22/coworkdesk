// CoworkDesk web client — сессия хранится в HttpOnly cookie (credentials: 'include').

const $ = (sel) => document.querySelector(sel);
const authSection = $('#authSection');
const appSection = $('#appSection');
const adminSection = $('#adminSection');
const userBar = $('#userBar');
const userGreeting = $('#userGreeting');
const authError = $('#authError');
const toast = $('#toast');

let currentUser = null;
let lastSearch = { start: '', end: '' };

function showToast(msg, isError = false) {
  toast.textContent = msg;
  toast.classList.remove('hidden');
  toast.style.borderColor = isError ? 'var(--danger)' : 'var(--success)';
  toast.style.color = isError ? 'var(--danger)' : 'var(--success)';
  setTimeout(() => toast.classList.add('hidden'), 3500);
}

async function api(method, path, body) {
  const opts = { method, credentials: 'include', headers: {} };
  if (body) {
    opts.headers['Content-Type'] = 'application/json';
    opts.body = JSON.stringify(body);
  }
  const res = await fetch(path, opts);
  const data = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(data.error || res.statusText);
  return data;
}

function toApiDatetime(localValue) {
  if (!localValue) return '';
  const s = localValue.replace('T', ' ');
  return s.length === 16 ? s + ':00' : s;
}

function defaultDatetimeLocal(offsetHours) {
  const d = new Date();
  d.setHours(d.getHours() + offsetHours, 0, 0, 0);
  const pad = (n) => String(n).padStart(2, '0');
  return `${d.getFullYear()}-${pad(d.getMonth()+1)}-${pad(d.getDate())}T${pad(d.getHours())}:00`;
}

function showAuth() {
  authSection.classList.remove('hidden');
  appSection.classList.add('hidden');
  userBar.classList.add('hidden');
  currentUser = null;
}

function showApp(user) {
  currentUser = user;
  authSection.classList.add('hidden');
  appSection.classList.remove('hidden');
  userBar.classList.remove('hidden');
  userGreeting.textContent = `${user.name} (${user.role === 'admin' ? 'админ' : 'пользователь'})`;
  adminSection.classList.toggle('hidden', user.role !== 'admin');
  loadZones();
  loadBookings();
}

async function restoreSession() {
  try {
    const data = await api('GET', '/api/me');
    if (data.user) showApp(data.user);
  } catch {
    showAuth();
  }
}

// --- Tabs ---
document.querySelectorAll('.tab').forEach((tab) => {
  tab.addEventListener('click', () => {
    document.querySelectorAll('.tab').forEach((t) => t.classList.remove('active'));
    tab.classList.add('active');
    const name = tab.dataset.tab;
    $('#loginForm').classList.toggle('hidden', name !== 'login');
    $('#registerForm').classList.toggle('hidden', name !== 'register');
    authError.classList.add('hidden');
  });
});

// --- Auth ---
$('#loginForm').addEventListener('submit', async (e) => {
  e.preventDefault();
  authError.classList.add('hidden');
  const fd = new FormData(e.target);
  try {
    const data = await api('POST', '/api/login', {
      email: fd.get('email'),
      password: fd.get('password'),
    });
    showApp(data.user);
    showToast('Добро пожаловать!');
  } catch (err) {
    authError.textContent = err.message;
    authError.classList.remove('hidden');
  }
});

$('#registerForm').addEventListener('submit', async (e) => {
  e.preventDefault();
  authError.classList.add('hidden');
  const fd = new FormData(e.target);
  try {
    const data = await api('POST', '/api/register', {
      email: fd.get('email'),
      name: fd.get('name'),
      password: fd.get('password'),
    });
    showApp(data.user);
    showToast('Регистрация успешна');
  } catch (err) {
    authError.textContent = err.message;
    authError.classList.remove('hidden');
  }
});

$('#btnLogout').addEventListener('click', async () => {
  try { await api('POST', '/api/logout'); } catch (_) {}
  showAuth();
  showToast('Вы вышли из системы');
});

// --- Zones ---
async function loadZones() {
  const data = await api('GET', '/api/zones');
  const sel = $('#zoneSelect');
  const adminSel = $('#adminZoneSelect');
  sel.innerHTML = '<option value="">Все зоны</option>';
  adminSel.innerHTML = '';
  data.zones.forEach((z) => {
    sel.innerHTML += `<option value="${z.id}">${z.name}</option>`;
    adminSel.innerHTML += `<option value="${z.id}">${z.name}</option>`;
  });
}

// --- Search ---
const searchForm = $('#searchForm');
searchForm.start.value = defaultDatetimeLocal(24);
searchForm.end.value = defaultDatetimeLocal(32);

searchForm.addEventListener('submit', async (e) => {
  e.preventDefault();
  const fd = new FormData(e.target);
  const start = toApiDatetime(fd.get('start'));
  const end = toApiDatetime(fd.get('end'));
  const zone = fd.get('zone');
  lastSearch = { start, end };
  let url = `/api/search?start=${encodeURIComponent(start)}&end=${encodeURIComponent(end)}`;
  if (zone) url += `&zone=${zone}`;
  try {
    const data = await api('GET', url);
    const list = $('#desksList');
    if (!data.desks.length) {
      list.innerHTML = '<p class="hint">Свободных мест нет</p>';
      return;
    }
    list.innerHTML = data.desks.map((d) => `
      <div class="desk-item">
        <div>
          <strong>${d.code}</strong>
          <div class="desk-meta">зона ${d.zoneId}${d.hasMonitor ? ' · монитор' : ''}${d.nearWindow ? ' · у окна' : ''}</div>
        </div>
        <button class="btn btn-primary btn-sm" data-book="${d.id}">Забронировать</button>
      </div>
    `).join('');
    list.querySelectorAll('[data-book]').forEach((btn) => {
      btn.addEventListener('click', () => bookDesk(parseInt(btn.dataset.book, 10)));
    });
  } catch (err) {
    showToast(err.message, true);
  }
});

async function bookDesk(deskId) {
  if (!lastSearch.start) {
    showToast('Сначала выполните поиск', true);
    return;
  }
  try {
    await api('POST', '/api/book', {
      deskId,
      start: lastSearch.start,
      end: lastSearch.end,
    });
    showToast('Место забронировано!');
    searchForm.dispatchEvent(new Event('submit'));
    loadBookings();
  } catch (err) {
    showToast(err.message, true);
  }
}

// --- Bookings ---
async function loadBookings() {
  try {
    const data = await api('GET', '/api/bookings');
    const list = $('#bookingsList');
    if (!data.bookings.length) {
      list.innerHTML = '<p class="hint">Броней пока нет</p>';
      return;
    }
    list.innerHTML = data.bookings.map((b) => `
      <div class="booking-item">
        <div>
          <strong>${b.deskCode}</strong>
          <div class="desk-meta">${b.start} — ${b.end} · ${b.status}</div>
        </div>
        ${b.status === 'active' ? `<button class="btn btn-ghost btn-sm" data-cancel="${b.id}">Отменить</button>` : ''}
      </div>
    `).join('');
    list.querySelectorAll('[data-cancel]').forEach((btn) => {
      btn.addEventListener('click', async () => {
        try {
          await api('POST', '/api/cancel', { bookingId: parseInt(btn.dataset.cancel, 10) });
          showToast('Бронь отменена');
          loadBookings();
        } catch (err) {
          showToast(err.message, true);
        }
      });
    });
  } catch (err) {
    showToast(err.message, true);
  }
}

$('#btnRefreshBookings').addEventListener('click', loadBookings);

// --- Admin ---
const reportForm = $('#reportForm');
reportForm.start.value = defaultDatetimeLocal(-24 * 30);
reportForm.end.value = defaultDatetimeLocal(24 * 30);

reportForm.addEventListener('submit', async (e) => {
  e.preventDefault();
  const fd = new FormData(e.target);
  const start = toApiDatetime(fd.get('start'));
  const end = toApiDatetime(fd.get('end'));
  try {
    const data = await api('GET', `/api/admin/report?start=${encodeURIComponent(start)}&end=${encodeURIComponent(end)}`);
    const rows = data.zones.map((z) =>
      `<tr><td>${z.name}</td><td>${z.booked}/${z.total}</td><td>${z.occupancyPct.toFixed(1)}%</td><td>${z.revenue.toFixed(0)} ₽</td></tr>`
    ).join('');
    $('#reportOut').innerHTML = `<table class="report-table"><thead><tr><th>Зона</th><th>Занято</th><th>%</th><th>Выручка</th></tr></thead><tbody>${rows}</tbody></table>`;
  } catch (err) {
    showToast(err.message, true);
  }
});

$('#addDeskForm').addEventListener('submit', async (e) => {
  e.preventDefault();
  const fd = new FormData(e.target);
  try {
    await api('POST', '/api/admin/desks', {
      zoneId: parseInt(fd.get('zoneId'), 10),
      code: fd.get('code'),
      hasMonitor: fd.get('hasMonitor') === 'on',
      nearWindow: fd.get('nearWindow') === 'on',
    });
    showToast('Место добавлено');
    e.target.reset();
  } catch (err) {
    showToast(err.message, true);
  }
});

// --- Init: восстановить сессию из cookie ---
restoreSession();
