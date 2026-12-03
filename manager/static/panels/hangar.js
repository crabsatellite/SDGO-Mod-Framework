import {e,button} from '/panel_helpers.js';

function renderStatus(box,state){
 box.replaceChildren(e('h3','服务端状态'));
 const list=e('ul');
 const add=(label,text)=>list.append(e('li',`${label}：${text}`));
 add('安装状态',state.installed?'已安装（整理、批量 GB 回收与防误删保护均就绪）':'未安装');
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
  add('机体删除防串号保护',state.delete_guard_installed?'已启用':'未启用');
 }
 if(state.delete_audit_rows!==undefined)add('删除审计留痕条数',String(state.delete_audit_rows));
 if(state.receipts_preserved)add('历史回执与审计', '已完整保留');
 box.append(list);
}

export async function mount(root,ctx){
 const intro=e('section',undefined,'manager-card');
 intro.append(
  e('h2','机库整理与批量回收服务端'),
  e('p','玩家在游戏的「机体管理」页整理或预览回收。整理只写槽位；GB 回收在两次确认后按所选实例批量执行，服务器核对归属、保护条件、保留数量和奖励，删除与 GB 入账在同一事务完成。完成后客户端会自动当场刷新机库和 GB，无需重新登录（仅极少数未确认结果时提示重新登录核对）。'),
  e('p','服主选择包含 DB Game、DB Member 和 DB StoreBilling 的原生服务器 INI 后安装一次。玩家不需要数据库配置，日常使用不依赖 Manager 常驻。此处不操作任何玩家的库存。','muted')
 );
 root.append(intro);
 const actions=e('div',undefined,'actions'),result=e('section',undefined,'manager-card');root.append(actions,result);
 let state=await ctx.request('/api/state',undefined,'GET');
 renderStatus(result,state);
 for(const [id,label] of [['state','检查服务端'],['install','安装或更新服务端'],['remove','卸载服务端整理与回收通道']]){
  actions.append(button(label,async()=>{
   if(id==='remove'&&!confirm('确认卸载服务端整理与批量回收通道？已保留的删除审计记录和任务回执不会丢失。'))return;
   state=await ctx.request('/api/'+id,id==='state'?undefined:{revision:state.revision},id==='state'?'GET':'POST');
   renderStatus(result,state);
   if(id==='install')ctx.message('机库整理与批量回收服务端已安装/更新。');
   if(id==='remove')ctx.message('已卸载服务端通道，审计与回执已保留。');
  },ctx,id==='install'?'primary':''));
 }
}
