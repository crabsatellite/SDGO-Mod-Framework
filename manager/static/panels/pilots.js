import {e, button} from '/panel_helpers.js';

export async function mount(root, ctx) {
 const intro = e('section', undefined, 'manager-card');
 intro.append(
  e('h2', '机师装备管理'),
  e('p', '管理可重复使用的机师档案与账号持有状态。玩家在游戏内机体详情页为任意机体装配或调换已持有机师；对局结算或机体拆解均由服务端触发器自动保护与解绑，机师所有权永久保留。'),
  e('p', '配置目录条目需填入游戏中已存在的技能编号，以及可选的客户端觉醒语音／切入 `.txr` 资源路径（均由服主按当前包资源配置，不硬编码版权资源）。', 'muted')
 );
 root.append(intro);

 const statusCard = e('section', undefined, 'manager-card');
 const catalogCard = e('section', undefined, 'manager-card');
 const accountCard = e('section', undefined, 'manager-card');
 root.append(statusCard, catalogCard, accountCard);

 let currentRevision = '';
 let currentCatalog = [];

 async function loadStatus() {
  const st = await ctx.get('/api/status');
  currentRevision = st.revision || '';
  currentCatalog = st.catalog || [];
  renderStatus(st);
  renderCatalog(st);
 }

 function renderStatus(st) {
  statusCard.replaceChildren(e('h2', '数据库结构状态'));
  if (!st.configured) {
   statusCard.append(e('p', '请先在上方填写并保存包含 [DB Game] 的 WorldServer.ini。', 'muted'));
   return;
  }
  const ul = e('ul');
  ul.append(
   e('li', `安装状态：${st.installed ? '已就绪（全部表与 SkillPartID 保护触发器均已安装）' : '待安装或更新'}`),
   e('li', `目录机师数：${(st.catalog || []).length}`),
   e('li', `玩家持有记录：${st.ownership_count ?? 0} 条，当前已装配机体：${st.assignment_count ?? 0} 台`)
  );
  if (st.missing_objects && st.missing_objects.length) {
   ul.append(e('li', `缺失对象：${st.missing_objects.join(', ')}`));
  }
  statusCard.append(ul);
  const actions = e('div', undefined, 'actions');
  actions.append(
   button(st.installed ? '校验 / 修复数据表与触发器' : '安装机师装备数据表与触发器', async () => {
    await ctx.post('/api/install-schema', {revision: currentRevision});
    await loadStatus();
    ctx.message('机师装备数据库结构已就绪。');
   }, 'ui-btn is-primary'),
   button('刷新状态', loadStatus, 'ui-btn is-ghost')
  );
  statusCard.append(actions);
 }

 function renderCatalog(st) {
  catalogCard.replaceChildren(e('h2', '机师目录配置'));
  if (!st.configured || !st.installed) {
   catalogCard.append(e('p', '安装数据库结构后即可新增或编辑机师条目。', 'muted'));
   return;
  }
  const grid = e('div', undefined, 'settings-grid');
  const fields = {};
  const addInput = (key, label, type = 'text', placeholder = '') => {
   const lbl = e('label', undefined, 'settings-field');
   lbl.append(e('span', label, 'field-head'));
   const inp = document.createElement('input');
   inp.type = type;
   if (placeholder) inp.placeholder = placeholder;
   lbl.append(inp);
   grid.append(lbl);
   fields[key] = inp;
   return inp;
  };
  addInput('pilot_id', '机师编号 (PilotId)', 'number', '例如 1');
  addInput('name', '显示名称', 'text', '例如 自定义机师 01');
  addInput('native_skill_id', '绑定原生技能编号', 'number', '例如 11001');
  addInput('awaken_voice_path', '觉醒语音相对路径（可选）', 'text', 'sound\\...\\.wav');
  addInput('cutin_texture_path', '切入立绘相对路径（可选）', 'text', 'txrs\\...\\.txr');
  const styleInp = addInput('cutin_style', '切入样式编号', 'number', '0');
  styleInp.value = '0';

  const enabledLbl = e('label', undefined, 'settings-field');
  enabledLbl.append(e('span', '启用状态', 'field-head'));
  const enabledChk = document.createElement('input');
  enabledChk.type = 'checkbox';
  enabledChk.checked = true;
  enabledLbl.append(enabledChk);
  grid.append(enabledLbl);

  const formActs = e('div', undefined, 'actions');
  formActs.append(
   button('保存 / 更新机师条目', async () => {
    await ctx.post('/api/catalog/save', {
     revision: currentRevision,
     pilot_id: Number(fields.pilot_id.value),
     name: fields.name.value,
     native_skill_id: Number(fields.native_skill_id.value),
     awaken_voice_path: fields.awaken_voice_path.value,
     cutin_texture_path: fields.cutin_texture_path.value,
     cutin_style: Number(styleInp.value || 0),
     enabled: enabledChk.checked,
    });
    await loadStatus();
    await loadAccounts();
    ctx.message('机师目录条目已保存。');
   }, 'ui-btn is-primary')
  );
  catalogCard.append(grid, formActs);

  if (!currentCatalog.length) {
   catalogCard.append(e('p', '尚无机师条目，可在上方新建。', 'muted'));
   return;
  }
  const table = document.createElement('table');
  table.className = 'data-table';
  const thead = e('thead'), hr = e('tr');
  for (const col of ['编号', '名称', '技能ID', '语音', '立绘', '状态', '持有/装配', '操作']) hr.append(e('th', col));
  thead.append(hr);
  table.append(thead);
  const tbody = e('tbody');
  for (const row of currentCatalog) {
   const tr = e('tr');
   const op = e('td', undefined, 'actions');
   op.append(
    button('编辑', () => {
     fields.pilot_id.value = row.pilot_id;
     fields.name.value = row.name;
     fields.native_skill_id.value = row.native_skill_id;
     fields.awaken_voice_path.value = row.awaken_voice_path;
     fields.cutin_texture_path.value = row.cutin_texture_path;
     styleInp.value = row.cutin_style;
     enabledChk.checked = row.enabled;
    }, 'ui-btn is-ghost is-small'),
    button('删除', async () => {
     const force = row.assigned_count > 0;
     if (force && !confirm(`机师 #${row.pilot_id} 当前有 ${row.assigned_count} 台机体正在装配，确认解除并删除吗？`)) return;
     await ctx.post('/api/catalog/delete', {revision: currentRevision, pilot_id: row.pilot_id, force});
     await loadStatus();
     await loadAccounts();
     ctx.message(`已删除机师 #${row.pilot_id}。`);
    }, 'ui-btn is-ghost is-small')
   );
   tr.append(
    e('td', `#${row.pilot_id}`),
    e('td', row.name),
    e('td', String(row.native_skill_id)),
    e('td', row.awaken_voice_path || '—'),
    e('td', row.cutin_texture_path || '—'),
    e('td', row.enabled ? '启用' : '停用'),
    e('td', `${row.owner_count} 人 / ${row.assigned_count} 机`),
    op
   );
   tbody.append(tr);
  }
  table.append(tbody);
  catalogCard.append(table);
 }

 const searchInput = document.createElement('input');
 searchInput.type = 'text';
 searchInput.placeholder = '输入账号数字或机师名关键字';
 const grantPilotSel = document.createElement('select');
 const accountTableWrap = e('div');

 async function loadAccounts() {
  accountCard.replaceChildren(e('h2', '玩家发放与回收'));
  if (!currentCatalog.length) {
   accountCard.append(e('p', '请先配置至少一条机师目录后再向玩家发放。', 'muted'));
   return;
  }
  grantPilotSel.replaceChildren();
  for (const p of currentCatalog) {
   grantPilotSel.add(new Option(`#${p.pilot_id} ${p.name} (技能 ${p.native_skill_id})`, String(p.pilot_id)));
  }
  const bar = e('div', undefined, 'actions');
  bar.append(searchInput, button('查询账号', async () => {
   await renderAccounts();
  }, 'ui-btn is-primary'), grantPilotSel);
  accountCard.append(bar, accountTableWrap);
  await renderAccounts();
 }

 async function renderAccounts() {
  const res = await ctx.get('/api/accounts?q=' + encodeURIComponent(searchInput.value.trim()));
  accountTableWrap.replaceChildren();
  const accounts = res.accounts || [];
  if (!accounts.length) {
   accountTableWrap.append(e('p', '未找到匹配账号。', 'muted'));
   return;
  }
  const table = document.createElement('table');
  table.className = 'data-table';
  const thead = e('thead'), hr = e('tr');
  for (const c of ['账号', '机师名', '已持有机师与装配机体', '操作']) hr.append(e('th', c));
  thead.append(hr);
  table.append(thead);
  const tbody = e('tbody');
  for (const acc of accounts) {
   const tr = e('tr');
   const ownedTd = e('td');
   if (!acc.owned_pilots.length) {
    ownedTd.textContent = '无';
   } else {
    for (const op of acc.owned_pilots) {
     const tag = op.assigned_unit_uid
      ? `#${op.pilot_id} ${op.name}（装备于 #${op.assigned_unit_id ?? '?'} / UID ${op.assigned_unit_uid}）`
      : `#${op.pilot_id} ${op.name}（空闲）`;
     const rowDiv = e('div', undefined, 'actions');
     rowDiv.append(
      e('span', tag),
      button('收回', async () => {
       await ctx.post('/api/revoke', {
        revision: currentRevision,
        account_number: acc.account_number,
        pilot_id: op.pilot_id,
       });
       await loadStatus();
       await renderAccounts();
       ctx.message(`已从账号 #${acc.account_number} 收回机师 #${op.pilot_id}。`);
      }, 'ui-btn is-ghost is-small')
     );
     ownedTd.append(rowDiv);
    }
   }
   const opTd = e('td');
   opTd.append(button('发放所选机师', async () => {
    await ctx.post('/api/grant', {
     revision: currentRevision,
     account_number: acc.account_number,
     pilot_id: Number(grantPilotSel.value),
    });
    await loadStatus();
    await renderAccounts();
    ctx.message(`已向账号 #${acc.account_number} 发放机师 #${grantPilotSel.value}。`);
   }, 'ui-btn is-small'));
   tr.append(e('td', String(acc.account_number)), e('td', acc.pilot_name), ownedTd, opTd);
   tbody.append(tr);
  }
  table.append(tbody);
  accountTableWrap.append(table);
 }

 await loadStatus();
 await loadAccounts();
}
