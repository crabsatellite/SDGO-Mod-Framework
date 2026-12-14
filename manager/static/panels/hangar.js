import {e,button} from '/panel_helpers.js';

function renderStatus(box,state){
 box.replaceChildren(e('h3','服务端状态'));
 const list=e('ul');
 const add=(label,text)=>list.append(e('li',`${label}：${text}`));
 add('安装状态',state.installed?'已安装（整理、批量 GB 回收、设计图清理与防误删保护均就绪）':'未安装');
 if(state.version)add('服务端通道版本',state.version);
 const activationMap={
  hot_reload:'热生效（玩家无需重新登录或重启服务端，游戏内自动当场刷新）',
  configure_server:'请先在上方填写服务器 INI 路径',
  server_install_required:'需要安装服务端通道后方可使用',
 };
 add('生效方式',activationMap[state.activation]||state.activation||'—');
 if(state.installed){
  add('已完成整理次数',String(state.completed_requests??0));
  if(state.last_completed_utc)add('最近整理时间 (UTC)',state.last_completed_utc);
  add('批量 GB 回收通道',state.gb_batch_installed?'已启用':'未启用');
  add('重复设计图清理通道',state.blueprint_cleanup_installed?'已启用':'未启用');
  add('机体删除防串号保护',state.delete_guard_installed?'已启用':'未启用');
 }
 if(state.delete_audit_rows!==undefined)add('机体删除审计留痕条数',String(state.delete_audit_rows));
 if(state.blueprint_audit_rows!==undefined)add('设计图清理审计留痕条数',String(state.blueprint_audit_rows));
 if(state.receipts_preserved)add('历史回执与审计', '已完整保留');
 box.append(list);
}

function renderBlueprintPreview(box,preview,onExecute){
 box.replaceChildren();
 if(!preview){
  box.append(e('p','选择账号与清理条件后点击「预览清理清单」。仅在您二次确认后才会删卡并发放 GB。','muted'));
  return;
 }
 const summary=e('p',`预计清理 ${preview.expected_count} 张设计图（共 ${preview.groups.length} 种），累计返还 ${preview.expected_gb} GB`);
 box.append(summary);
 if(!preview.groups.length){
  box.append(e('p','当前筛选条件下没有可清理的设计图。','muted'));
  return;
 }
 const table=document.createElement('table');table.className='data-table';
 const thead=document.createElement('thead'),hr=document.createElement('tr');
 for(const label of ['设计图','目标机体','拥有永久机体','总张数','清理张数','单张返还','小计 GB'])hr.append(e('th',label));
 thead.append(hr);table.append(thead);
 const tbody=document.createElement('tbody');
 for(const g of preview.groups){
  const tr=document.createElement('tr');
  tr.append(
   e('td',`${g.blueprint_name} (#${g.mix_tree_item_id})`),
   e('td',`${g.target_unit_name} (#${g.out_unit_id})`),
   e('td',g.owned_target?'是':'否'),
   e('td',String(g.total_copies)),
   e('td',String(g.delete_count)),
   e('td',String(g.repay_point)),
   e('td',String(g.subtotal_gb))
  );
  tbody.append(tr);
 }
 table.append(tbody);box.append(table);
 const actRow=e('div',undefined,'actions');
 const execBtn=e('button',`确认清理 ${preview.expected_count} 张并返还 ${preview.expected_gb} GB`,'ui-btn is-primary');
 execBtn.type='button';execBtn.onclick=onExecute;
 actRow.append(execBtn);box.append(actRow);
}

export async function mount(root,ctx){
 const intro=e('section',undefined,'manager-card');
 intro.append(
  e('h2','机库整理与批量回收服务端'),
  e('p','玩家在游戏的「机体管理」页整理或预览回收。整理只写槽位；GB 回收与下方设计图清理均在预览核对并确认后在服务端单事务内完成，记录完整审计留痕并原子发放 GB 余额。'),
  e('p','服主选择包含 DB Game、DB Member 和 DB StoreBilling 的原生服务器 INI 后安装一次。下方「重复设计图一键清理」仅对选定账号执行明确的预览+二次确认清理，建议玩家重开设计图分页或小退查看最新设计图列表。','muted')
 );
 root.append(intro);
 const actions=e('div',undefined,'actions'),result=e('section',undefined,'manager-card');root.append(actions,result);
 const bpCard=e('section',undefined,'manager-card');
 bpCard.append(e('h2','重复设计图一键清理'),e('p','按重复份数（默认每种保留 1 张）或「已拥有永久目标机体」批量清理设计图并按原价返还 GB。','muted'));
 const controls=e('div',undefined,'settings-grid'),bpResult=e('div');
 const acctSel=document.createElement('select'),modeSel=document.createElement('select'),keepInput=document.createElement('input');
 keepInput.type='number';keepInput.min='1';keepInput.max='20';keepInput.value='1';
 for(const [v,t] of [['duplicates_keep1','仅清理重复设计图（保留 N 张）'],['owned_unit','仅清理已拥有永久目标机体的设计图'],['both','两者合并（已拥有清全，未拥有留 N 张）']])modeSel.add(new Option(t,v));
 const addField=(label,el)=>{const l=e('label',undefined,'settings-field');l.append(e('span',label,'field-head'),el);controls.append(l);};
 addField('目标账号 / 机师名',acctSel);addField('筛选规则',modeSel);addField('未拥有机体每款保留张数',keepInput);
 modeSel.onchange=()=>{keepInput.disabled=modeSel.value==='owned_unit';};
 const bpActions=e('div',undefined,'actions');
 bpCard.append(controls,bpActions,bpResult);
 root.append(bpCard);

 let state=await ctx.request('/api/state',undefined,'GET');
 let latestPreview=null;
 const loadAccounts=async()=>{
  acctSel.replaceChildren();
  if(!state.blueprint_cleanup_installed){renderBlueprintPreview(bpResult,null);return;}
  try{
   const data=await ctx.request('/api/accounts',undefined,'GET');
   for(const a of data.accounts||[])acctSel.add(new Option(`${a.pilot} (#${a.account_number}) · ${a.blueprint_count} 张设计图`,String(a.account_number)));
   if(!acctSel.options.length)acctSel.add(new Option('暂无可用账号',''));
  }catch{acctSel.add(new Option('读取账号失败',''));}
  renderBlueprintPreview(bpResult,null);
 };
 const runPreview=async()=>{
  if(!acctSel.value)throw Error('请先选择目标账号');
  const mode=modeSel.value,keep=mode==='owned_unit'?0:Math.max(1,Math.min(20,Number(keepInput.value)||1));
  latestPreview=await ctx.request('/api/blueprints/preview',{account_number:Number(acctSel.value),mode,keep_copies:keep,revision:state.revision});
  renderBlueprintPreview(bpResult,latestPreview,async()=>{
   if(!latestPreview)return;
   if(!confirm(`再次确认：立即从账号 #${latestPreview.account_number} 清理 ${latestPreview.expected_count} 张设计图并原子发放 ${latestPreview.expected_gb} GB？\n（执行前会复核库存与摘要，如有变动将自动中止）`))return;
   try{
    const res=await ctx.request('/api/blueprints/execute',{account_number:latestPreview.account_number,mode:latestPreview.mode,keep_copies:latestPreview.keep_copies,expected_count:latestPreview.expected_count,expected_gb:latestPreview.expected_gb,preview_digest:latestPreview.preview_digest,revision:state.revision});
    ctx.message(`已清理 ${res.deleted_count} 张设计图并返还 ${res.granted_gb} GB`+(res.new_gp!==null?`（当前余额 ${res.new_gp} GB）`:''));
    latestPreview=null;await loadAccounts();state=await ctx.request('/api/state',undefined,'GET');renderStatus(result,state);
   }catch(err){ctx.message(err.message,true);}
  });
 };
 bpActions.append(button('刷新账号列表',loadAccounts,ctx,''),button('预览清理清单',runPreview,ctx,'primary'));

 renderStatus(result,state);
 await loadAccounts();
 for(const [id,label] of [['state','检查服务端'],['install','安装或更新服务端'],['remove','卸载服务端整理与回收通道']]){
  actions.append(button(label,async()=>{
   if(id==='remove'&&!confirm('确认卸载服务端整理与批量回收通道？已保留的删除审计记录和任务回执不会丢失。'))return;
   state=await ctx.request('/api/'+id,id==='state'?undefined:{revision:state.revision},id==='state'?'GET':'POST');
   renderStatus(result,state);await loadAccounts();
   if(id==='install')ctx.message('机库整理、批量回收与设计图清理服务端已安装/更新。');
   if(id==='remove')ctx.message('已卸载服务端通道，审计与回执已保留。');
  },ctx,id==='install'?'primary':''));
 }
}
