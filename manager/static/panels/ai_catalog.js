import {e,button,download} from '/panel_helpers.js';

function formatReason(report){
 const raw=String(report.reason||'').trim();
 if(!raw)return report.ready_to_install?'配套数据已就绪，可安装到客户端和 BattleServer。':'检查完成，请核对下方提示后生成。';
 if(raw.startsWith('Audit only'))return '当前仅执行只读容量检查；如需生成 AI 机体清单文件，请点击「生成配套清单」。';
 if(raw.startsWith('Paired data generated'))return 'AI 机体清单已生成！请继续点击下方按钮安装到客户端与 BattleServer，重启对战服后即可在游戏内体验。';
 if(/^[\x20-\x7E]+$/.test(raw))return report.ready_to_install?'AI 机体清单已就绪，可安装到客户端和 BattleServer。':'检查完成，请核对下方提示后生成。';
 return raw;
}

function renderResult(box,id,value){
 box.replaceChildren();
 if(id==='install_client'||id==='install_server'){
  const status=value.result;
  const label=id==='install_client'?'客户端':'BattleServer';
  const msg=status==='installed'?`${label}安装完成，重启对应程序后生效。`:status==='unchanged'?`${label}已经是当前最新清单，无需修改。`:`${label}操作结果：${status}`;
  box.append(e('h3','安装结果'),e('p',msg));
  return;
 }
 const report=value.report||{};
 const levels=report.levels?Object.entries(report.levels).map(([k,v])=>`等级 ${k}：${v} 台`).join(' · '):'—';
 box.append(
  e('h3',id==='generate'?'清单已生成':'目录检查结果'),
  e('p',`输出目录：${value.output||'—'}`,'muted'),
  e('p',`可出击候选机体：${report.candidate_count??0} 台（${levels}）`),
  e('p',`可用 NPC 槽位剩余：${report.npc_slots_free??'—'}（容量检查：${report.npc_capacity_ok?'通过':'不足'}）`),
  e('p',formatReason(report))
 );
 if(Array.isArray(report.levels_exceeding_legacy_buffer)&&report.levels_exceeding_legacy_buffer.length){
  box.append(e('p',`注意：等级 ${report.levels_exceeding_legacy_buffer.join('、')} 超出旧版列表长度，需使用配套 ai_catalog 组件扩展。`,'muted'));
 }
}

export async function mount(root,ctx){
 const intro=e('section',undefined,'manager-card');
 intro.append(
  e('h2','AI 机体清单生成与安装'),
  e('p','把本服可出击的自定义与原版机体统一编入 AI 机体池，供对战 AI 与任务 AI 队友使用。','muted'),
  e('ol',undefined,'muted')
 );
 const steps=intro.querySelector('ol');
 for(const step of [
  '在上方「工作目录与配置文件路径」填写「游戏服务器配置文件（WorldServer.ini，用于读取机体表）」与「配套客户端目录」；如启用了「开发者选项」，也可另填「目录表 JSON 来源目录（二选一）」、「已解包的配套 gdrs 目录」及「上一版 catalog.json（更新时使用）」（留空时自动沿用上一次生成的清单，避免复用旧机体编号）。',
  '先点「检查目录」确认机体与武器依赖完整，再点「生成配套清单」。',
  '关闭对应的客户端和 BattleServer 后分别点击安装（需已填写「配套 Mod 包或框架 stage 目录」），或点击「导出玩家更新包」分发给玩家。'
 ]){steps.append(e('li',step));}
 root.append(intro);
 const actions=e('div',undefined,'actions'),result=e('section',undefined,'manager-card');
 result.append(e('p','尚未执行操作；请按上述步骤检查并生成。','muted'));
 root.append(actions,result);
 for(const [id,label] of [['check','检查目录'],['generate','生成配套清单'],['install_client','安装到所选客户端'],['install_server','安装到所选 BattleServer'],['export','导出玩家更新包']]){
  actions.append(button(label,async()=>{
   if(id.startsWith('install')&&!confirm('确认安装到工作区中选定的目标目录？安装前请先关闭对应的客户端或 BattleServer。'))return;
   const value=await ctx.request('/api/'+id,{});
   if(value instanceof Response){
    await download(value,'SDGO-AI-catalog-client.zip');
    result.replaceChildren(e('h3','导出完成'),e('p','玩家更新包 SDGO-AI-catalog-client.zip 已开始下载。'));
    ctx.message('玩家更新包已导出。');
   }else{
    renderResult(result,id,value);
    ctx.message(id==='generate'?'AI 机体清单已生成。':'操作已完成。');
   }
  },ctx,id==='generate'?'primary':''));
 }
}
