import {e,button} from '/panel_helpers.js';

export async function mount(root,ctx){
 let data=await ctx.request('/api/status',undefined,'GET');
 const head=e('section',undefined,'manager-card'), list=e('section',undefined,'manager-card');
 root.append(head,list);
 const query=e('input');query.type='search';query.placeholder='任务名称、任务编号或奖励物品';
 query.setAttribute('aria-label','查找任务');
 const filter=e('select');filter.setAttribute('aria-label','显示范围');
 for(const [key,title] of [['eligible','可配置任务'],['active','礼物盒发放'],['paired','配套机体任务'],['all','所有任务']])filter.add(new Option(title,key));
 const feedback=e('p','','muted');
 const rows=e('div');
 const form=e('div',undefined,'actions');form.append(query,filter);
 list.append(form,feedback,rows);
 async function update(path,body){
  data=await ctx.request(path,{...body,revision:data.revision});
  render();
 }
 function renderList(){
  const term=query.value.trim().toLowerCase();
  const selected=data.quests.filter(q=>{
   if(filter.value==='eligible'&&!q.supported&&!q.enabled&&!q.pair)return false;
   if(filter.value==='paired'&&!q.pair)return false;
   if(filter.value==='active'&&!q.enabled)return false;
   return [q.id,q.name,q.category,q.reward,q.ref,q.goal].join(' ').toLowerCase().includes(term);
  });
  rows.replaceChildren();
  feedback.textContent=selected.length?'匹配 '+selected.length+' 项，已启用礼物盒 '+data.quests.filter(q=>q.enabled).length+' 项。':'没有匹配的任务。';
  if(!selected.length)return;
  const table=e('table');table.style.width='100%';
  const tr=e('tr');
  for(const name of ['任务','完成次数','奖励','领取方式','已寄出','操作'])tr.append(e('th',name));
  const thead=e('thead');thead.append(tr);table.append(thead);
  const tbody=e('tbody');
  for(const q of selected){
   const row=e('tr'),name=e('td',q.name||'未命名任务');
   name.append(e('p','#'+q.id,'muted'));
   const reward=e('td',q.reward||'—');
   if(q.category)reward.append(e('p','#'+q.category+' × '+q.amount,'muted'));
   if(q.goal)name.append(e('p',q.goal,'muted'));
   const state=q.pair==='missing'?'待登记':q.pair==='conflict'?'两端定义或历史记录冲突':q.mismatch?'定义已变化，请重新核对':q.enabled?'礼物盒':q.supported?'原生领取':'沿用原生规则';
   const actions=e('td');
   if(q.pair==='missing'){
    const add=button('登记到服务端',async()=>{
     if(!window.confirm('登记「'+q.name+'」？任务需要 '+q.count+' 次，奖励为「'+q.reward+'」。登记后默认采用原生领取方式。'))return;
     await update('/api/register',{quest:q.id});
     ctx.message('已登记任务。可在本页切换为礼物盒发放。');
    },ctx,'ui-btn is-small');
    add.disabled=!data.installed;
    actions.append(add);
   }
   if(q.enabled||q.supported){
    const change=button(q.enabled?'恢复原生':'改发礼物盒',async()=>{
     if(!window.confirm('任务 #'+q.id+'「'+q.name+'」将'+(q.enabled?'恢复原生领取方式。':'在玩家提交任务后寄出礼物。')+'已发出的奖励不会重复发放。'))return;
     await update('/api/route',{quest:q.id,enabled:!q.enabled});
     ctx.message('已保存任务 #'+q.id+' 的领取方式。');
    },ctx,'ui-btn is-small');
    change.disabled=!data.installed;
    actions.append(change);
   }
   row.append(name,e('td',String(q.count||0)),reward,e('td',state),e('td',String(q.issued)),actions);
   tbody.append(row);
  }
  table.append(tbody);
  const wrap=e('div');wrap.style.overflowX='auto';wrap.append(table);rows.append(wrap);
 }
 function render(){
  head.replaceChildren(e('h2','任务领取'),e('p','玩家在任务页提交任务，再到「保管库 → 礼物」领取已寄出的奖励。'),
   e('p','可从配套客户端登记新增机体任务。已有任务不会被替换。直接发放游戏币和特殊解锁仍按原生规则处理。','muted'));
  const actions=e('div',undefined,'actions');
  if(!data.installed){
   head.append(e('p','先安装配套数据表和过程。安装不会替换原生过程，也不会给任何玩家发奖。'));
   actions.append(button('安装任务领取组件',async()=>{
    await update('/api/install',{});
    ctx.message('组件安装完成。请先更新客户端的礼物显示功能，再选择任务和启用服务端。');
   },ctx,'ui-btn is-primary'));
  }else{
   head.append(e('p','数据库组件已安装。先向玩家提供「任务领取 · 礼物显示」，再启用 World 端「任务领取 · 礼物盒」并重启服务。未启用的任务仍按原生规则处理。','muted'));
  }
  actions.append(button('刷新列表',async()=>{
   data=await ctx.request('/api/status',undefined,'GET');render();
  },ctx,'ui-btn is-small'));
  head.append(actions);renderList();
 }
 query.oninput=renderList;filter.onchange=renderList;render();
}
