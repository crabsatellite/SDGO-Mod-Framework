import {e,button} from '/panel_helpers.js';

export async function mount(root,ctx){
 let data=await ctx.request('/api/status',undefined,'GET');
 const head=e('section',undefined,'manager-card'), list=e('section',undefined,'manager-card');
 root.append(head,list);
 const query=e('input');query.type='search';query.placeholder='任务名称、任务编号或奖励物品';
 query.setAttribute('aria-label','查找任务');
 const filter=e('select');filter.setAttribute('aria-label','显示范围');
 for(const [key,title] of [['eligible','可配置任务'],['active','礼物盒发放'],['all','所有任务']])filter.add(new Option(title,key));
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
   if(filter.value==='eligible'&&!q.supported&&!q.enabled)return false;
   if(filter.value==='active'&&!q.enabled)return false;
   return [q.id,q.name,q.category,q.reward,q.ref].join(' ').toLowerCase().includes(term);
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
   const state=q.mismatch?'定义已变化，暂停寄送':q.enabled?'礼物盒':q.supported?'原生领取':'沿用原生规则';
   const actions=e('td');
   if(q.enabled||q.supported){
    const change=button(q.enabled?'恢复原生':'改发礼物盒',async()=>{
     if(!window.confirm('任务 #'+q.id+'「'+q.name+'」将'+(q.enabled?'恢复原生领取方式。':'在玩家提交任务后寄出礼物。')+'已发出的奖励不会重复发放。'))return;
     await update('/api/route',{quest:q.id,enabled:!q.enabled});
     ctx.message('已保存任务 #'+q.id+' 的领取方式。');
    },ctx,'ui-btn is-small');
    change.disabled=!data.installed;
    actions.append(change);
    if(ctx.developer&&q.supported){
     const product=e('input');product.type='number';product.min='1';product.max='2147483647';
     product.value=String(q.product);product.setAttribute('aria-label','任务 #'+q.id+' 的邮件展示编号');
     const save=button('保存展示编号并启用',async()=>{
      await update('/api/route',{quest:q.id,enabled:true,product:product.valueAsNumber});
      ctx.message('已保存礼物邮件展示编号。');
     },ctx,'ui-btn is-small');
     save.disabled=!data.installed;
     const label=e('label','邮件展示编号');label.append(product);actions.append(label,save);
    }
   }
   row.append(name,e('td',String(q.count||0)),reward,e('td',state),e('td',String(q.issued)),actions);
   tbody.append(row);
  }
  table.append(tbody);
  const wrap=e('div');wrap.style.overflowX='auto';wrap.append(table);rows.append(wrap);
 }
 function render(){
  head.replaceChildren(e('h2','任务领取'),e('p','玩家照常在任务页提交。改发礼物盒后，打开系统邮件里的附件才会获得物品。'),
   e('p','仅列出服务器已有定义。关闭中的任务、直接发放游戏币的任务和特殊解锁任务仍按原生规则处理。','muted'));
  const actions=e('div',undefined,'actions');
  if(!data.installed){
   head.append(e('p','先安装配套数据表和过程。安装不会替换原生过程，也不会给任何玩家发奖。'));
   actions.append(button('安装任务领取组件',async()=>{
    await update('/api/install',{});
    ctx.message('组件安装完成。请选定任务并启用 World 端的「任务领取 · 礼物盒」。');
   },ctx,'ui-btn is-primary'));
  }else{
   head.append(e('p','数据库组件已安装。请在对应 World 目录启用「任务领取 · 礼物盒」并重启服务。未启用的任务仍按原生规则处理。','muted'));
  }
  actions.append(button('刷新列表',async()=>{
   data=await ctx.request('/api/status',undefined,'GET');render();
  },ctx,'ui-btn is-small'));
  head.append(actions);renderList();
 }
 query.oninput=renderList;filter.onchange=renderList;render();
}
