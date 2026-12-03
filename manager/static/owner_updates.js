// The same Manager owns program updates, owner publication and player bindings.
export async function mountOwnerUpdates(ctx){
 const {root,request,element,button,message}=ctx;
 const lines=value=>value.split(/\r?\n/).map(s=>s.trim()).filter(Boolean);
 const field=(label,value='',multiline=false)=>{const input=element(multiline?'textarea':'input');input.value=value;input.className='ui-input';if(multiline){input.rows=3;input.style.width='100%';}const wrap=element('label',undefined,'field');wrap.style.display='grid';wrap.style.gap='6px';wrap.style.marginBottom='12px';wrap.append(element('span',label),input);return {wrap,input};};
 const run=fn=>async()=>{try{await fn();}catch(e){message(e.message,true);}};
 const program=element('section',undefined,'manager-card');
 const programDetails=element('details');
 programDetails.append(element('summary','官方框架下载源（高级，一般无需修改）'));
 const upstream=await request('/api/updates');
 if(upstream.program_managed_by_client){
  programDetails.append(element('p','当前管理器会跟随上方绑定的服主配置自动更新，避免版本不一致。如需自行管理，请先在下方切换为「服主 DIY」。','muted'));
 }else{
  const repo=field('官方框架仓库（GitHub：owner/repository）',upstream.repository);
  const customSourceDetails=element('details');
  customSourceDetails.style.marginTop='12px';
  customSourceDetails.append(element('summary','高级：自定义框架镜像源 JSON（一般无需修改）'));
  const gitSource=field('自定义框架源配置（JSON；官方 Release 或 Git SSH/HTTPS）',JSON.stringify(upstream.framework_source,null,2),true);
  customSourceDetails.append(gitSource.wrap,element('p','普通单机玩家与绝大多数服主无需改动此处；只有需要从自建 Git 镜像同步官方框架时才需填写。','muted'),button('保存自定义框架源',run(async()=>{await request('/api/updates',{action:'source',source:JSON.parse(gitSource.input.value)});message('已保存自定义框架源；Git 来源会复用本机已有凭据。');}),'ui-btn is-blue'));
  programDetails.append(element('p','用于检查官方模组框架与管理器本身的下载源。切换来源不会解除下方已绑定的服主联机配置。','muted'),repo.wrap,
   button('保存官方框架仓库',run(async()=>{await request('/api/updates',{action:'source',repository:repo.input.value.trim()});message('已保存官方框架仓库，现有模式与玩家配置绑定保持不变。');}),'ui-btn is-blue'),
   customSourceDetails);
 }
 program.append(programDetails);
 root.append(program);
 const runtimeCard=element('section',undefined,'manager-card');
 runtimeCard.append(element('h2','玩家联机同步：安装并跟随服主配置'),element('p','把服主发给你的配置地址（HTTPS 或 Git 链接）粘贴到下方，或点击「浏览…」选择服主给的离线 server-profile.json，然后点「一键安装／跟随服主配置」即可自动同步本服所需的 Mod 与自定义内容。','muted'));
 runtimeCard.append(element('p','同步完成后平时照常双击 GOnline.exe 即可进游戏；如果服主开启了启动自动更新，打开游戏时会自动检查并同步新版本。','muted'));
 const runtimeRows=element('div');runtimeCard.append(runtimeRows);root.prepend(runtimeCard);
 let runtimeDisposed=false,runtimeFingerprint='';
 async function refreshRuntime(){
  const state=await request('/api/client-updates');if(runtimeDisposed)return;
  const fingerprint=JSON.stringify(state);if(fingerprint===runtimeFingerprint)return;runtimeFingerprint=fingerprint;
  runtimeRows.replaceChildren();
  if(state.hosts.some(h=>h.source)){
   const automatic=element('input');automatic.type='checkbox';automatic.checked=state.automatic;
   automatic.onchange=async()=>{try{await request('/api/services/manager.client_updates',{action:automatic.checked?'start':'stop'});runtimeFingerprint='';}catch(e){automatic.checked=!automatic.checked;message(e.message,true);}};
   const label=element('label');label.append(automatic,document.createTextNode('管理器运行期间自动同步服主更新（游戏运行中会先等待游戏关闭）'));runtimeRows.append(label);
  }
  for(const host of state.hosts){
   const row=element('div',undefined,'manager-card'),r=host.result||{};
   const downloading=['queued','working'].includes(r.status);
   row.append(element('h3',host.name),element('p',host.source?.label||host.error||(host.mode==='owner'?'当前目录处于「服主 DIY」模式（如需改为跟随其他服主配置，请先在下方切回「单机／官方默认」）':'粘贴服主提供的配置地址，或选择离线 server-profile.json'),'muted'));
   const sourceInput=field('服主配置地址（HTTPS 或 Git 地址，每行一个）',(host.source?.schema_version===3?host.source.feeds||[]:host.pending?.feeds||[]).join('\n'),true);
   const offlineWrap=element('label',undefined,'field');offlineWrap.style.display='grid';offlineWrap.style.gap='6px';offlineWrap.style.marginBottom='12px';
   const offlineInput=element('input');offlineInput.value=host.pending?.offline||'';offlineInput.className='ui-input';offlineInput.placeholder='例如 D:\\Downloads\\server-profile.json';
   const offlineRow=element('div',undefined,'path-row');
   const pickOffline=button('浏览…',run(async()=>{const value=await request('/api/pick',{kind:'file'});if(value.path)offlineInput.value=value.path;}),'ui-btn is-ghost is-small');
   offlineRow.append(offlineInput,pickOffline);offlineWrap.append(element('span','或选择离线 server-profile.json 文件'),offlineRow);
   sourceInput.input.disabled=downloading;offlineInput.disabled=downloading;pickOffline.disabled=downloading;
   const bind=button('一键安装／跟随服主配置',run(async()=>{bind.disabled=true;try{const result=await request('/api/client-updates',{action:'profile_install',host:host.id,feeds:lines(sourceInput.input.value),offline:offlineInput.value.trim()||null});const cancelled=result.hosts.find(h=>h.id===host.id)?.result?.status==='cancelled';message(cancelled?'导入已取消，可随时继续。':'已绑定服主配置，正在开始同步 Mod 与内容。');await refreshRuntime();}finally{bind.disabled=false;}}),'ui-btn is-primary');bind.disabled=downloading;
   if(host.mode!=='owner')row.append(sourceInput.wrap,offlineWrap,bind);
    if(r.progress){
     const p=r.progress,phases={manifest:'正在读取服主配置清单',reuse:'正在核对本地已有文件',mirror:'正在从备用源核对同一文件',content:'正在下载并校验服主内容',content_archive:'正在下载服主内容包',framework:'正在下载并校验官方模组框架',owner_programme:'正在下载并校验本服专属补丁',staging:'正在整理并校验全部文件',install:'正在写入游戏目录'};
     const total=p.total_bytes||0,received=p.verified_bytes===undefined?(p.current_bytes||0):p.verified_bytes;
     const bar=element('progress');bar.style.width='100%';bar.style.accentColor='#2d8bd2';bar.max=total||p.total_files||1;
     if(total)bar.value=Math.min(total,received);else if(p.phase==='install')bar.value=p.verified_files||0;
     const size=n=>(n/1048576).toFixed(1)+' MiB';
     row.append(element('p',(phases[p.phase]||'正在处理')+(total?' · '+(p.verified_bytes!==undefined?'已校验 ':'已接收 ')+size(received)+' / '+size(total):'')+(p.verified_files!==undefined?' · '+(['reuse','install'].includes(p.phase)?'已处理 ':'已校验 ')+p.verified_files+' / '+p.total_files+' 个文件':''),'muted'),bar);
     if(p.wire_bytes)row.append(element('p','当前传输已接收 '+size(p.wire_bytes)+'（压缩传输，完成后自动校验）','muted'));
     if(p.file)row.append(element('p',p.file.split('/').slice(-2).join('/'),'muted'));
    }
    if(downloading)row.append(button('取消本次更新',run(async()=>{await request('/api/client-updates',{action:'cancel',host:host.id});message('正在取消；已校验的下载文件会保留，不会安装残缺文件。');await refreshRuntime();}),'ui-btn is-ghost'));
    if(host.source&&['cancelled','error'].includes(r.status))row.append(button('继续下载并安装',run(async()=>{await request('/api/client-updates',{action:'sync',host:host.id});await refreshRuntime();}),'ui-btn is-primary'));
    if(!host.source&&r.message)row.append(element('p',r.message,r.status==='error'?'error':'muted'));
   if(host.source){
    if(host.source.framework)row.append(element('p','官方框架源：'+host.source.framework.repository+' · '+host.source.framework.channel+'；服主内容源：'+host.source.label,'muted'));
    if(r.framework_version)row.append(element('p','已检查官方框架 '+r.framework_version+' · 内容版本 '+r.commit.slice(0,12),'muted'));
    if(r.owner_programme_revision)row.append(element('p','本服补丁第 '+r.owner_programme_revision+' 版','muted'));
    if(r.quarantined?.length)row.append(element('p',r.quarantined.length+' 个未在服主清单中的 Mod 文件已保留到本地备份目录，并移出加载路径。','muted'));
    if(host.recovery_required)row.append(button('恢复未完成更新',run(async()=>{await request('/api/client-updates',{action:'recover',host:host.id});await refreshRuntime();}),'ui-btn is-blue'));
    const busy=['queued','working'].includes(r.status),check=button('检查服主更新',run(async()=>{await request('/api/client-updates',{action:'check',host:host.id});await refreshRuntime();}),'ui-btn is-blue');check.disabled=busy;
    const unbind=button('解除服主绑定（切回单机／官方默认）',run(async()=>{if(!confirm('确定解除当前服主联机绑定并切回「单机／官方默认」吗？已下载的客户端文件与个人设置会保留。'))return;await request('/api/owner-updates',{action:'configure',host:host.id,mode:'starter'});runtimeFingerprint='';await refreshRuntime();if(typeof reload==='function'&&data)await reload();message('已解除服主绑定并切回「单机／官方默认」，已下载的客户端文件与个人设置已保留。');}),'ui-btn is-ghost');unbind.disabled=busy;
    const hostActions=element('div',undefined,'actions');hostActions.append(check,unbind);row.append(hostActions);
    if(r.status==='available'){
     const details=element('details');details.append(element('summary','查看待更新与移除的文件'),element('pre',[...(r.files||[]),...(r.retired||[]).map(n=>'移除：'+n)].join('\n')));
     row.append(element('p',r.changed_files+' 个文件需要更新，'+r.retired_files+' 个旧文件将备份到恢复目录；保留 '+(r.preserved_settings||0)+' 项本机个人设置。','muted'),details,button('确认安装更新',run(async()=>{await request('/api/client-updates',{action:'install',host:host.id,digest:r.digest});await refreshRuntime();}),'ui-btn is-primary'));
    }
    if(r.status==='restart_required')row.append(button('重启管理器完成自身更新',run(async()=>{await request('/api/client-updates',{action:'restart',host:host.id});message('正在切换，更新完成后管理器会自动重新打开。');}),'ui-btn is-primary'));
    const label={queued:'已加入队列，准备同步…',working:'正在下载并校验文件…',cancelled:'已取消本次更新（已下载的校验文件已保留，下次可继续）',current:'已是最新（本服 Mod 与内容均已就绪）',installed:'更新完成！可以直接启动游戏了',recovered:'已恢复到更新前的原文件',waiting:'游戏正在运行，关闭游戏后将自动完成安装',error:'更新未完成（已保护原有文件不被破坏）',restart_required:'需要重启管理器以完成自身更新'}[r.status]||'';
    row.append(element('p',label+(r.message?' · '+r.message:'')+(r.commit?' · '+r.commit.slice(0,8):''),r.status==='error'?'error':'muted'));
   }
   runtimeRows.append(row);
  }
 }
 await refreshRuntime();
 const runtimeTimer=setInterval(()=>refreshRuntime().catch(e=>message(e.message,true)),2000);
 const card=element('section',undefined,'manager-card');root.append(card);
 let data=await request('/api/owner-updates'),chosen=ctx.hostId||data.hosts[0]?.id,disposed=false;
 const ownerDetails=element('details'),ownerBody=element('div');
 ownerDetails.open=Boolean(ctx.owner||data.hosts.some(h=>h.mode==='owner'));
 ownerDetails.append(element('summary','服主自制（DIY）与玩家更新包发布'),ownerBody);
 card.append(ownerDetails);
 let resultNode=null,lastResult='';
 const statusNames={queued:'已排队',working:'处理中',published:'公开发布已校验',available:'有可用版本',installed:'已同步',waiting:'等待客户端关闭',error:'操作未完成'};
 function result(row){const r=row?.result||{};if(!resultNode)return;const key=JSON.stringify(r);if(key===lastResult)return;lastResult=key;resultNode.textContent=(statusNames[r.status]||'尚未执行')+(r.revision?' · 版本 '+r.revision:'')+(r.message?' · '+r.message:'');resultNode.className=r.status==='error'?'error':'muted';}
 async function reload(){data=await request('/api/owner-updates');if(!disposed)draw();}
 function draw(){
  ownerBody.replaceChildren();
  if(!data.hosts.length){ownerBody.append(element('p','先点击右上角「添加目录」加入客户端或服务端目录，再选择维护模式。','muted'));return;}
  if(!data.hosts.some(h=>h.id===chosen))chosen=data.hosts[0].id;
  const select=element('select');select.className='ui-input';
  for(const h of data.hosts){const o=element('option',h.name+' · '+({starter:'单机／官方默认',owner:'服主 DIY',player:'联机玩家'}[h.mode]||h.mode));o.value=h.id;select.append(o);}
  select.value=chosen;select.onchange=()=>{chosen=select.value;draw();};ownerBody.append(select);
  const h=data.hosts.find(h=>h.id===chosen);
  if(h.complete_runtime&&h.mode!=='owner'){
   const actions=element('div',undefined,'actions');
   actions.append(
    button('切换为服主 DIY',run(async()=>{await request('/api/owner-updates',{action:'configure',host:h.id,mode:'owner'});await reload();await refreshRuntime();message('已切换为「服主 DIY」，官方自动更新不会覆盖此目录。');}),'ui-btn is-blue'),
    button('解除服主绑定（切回单机／官方默认）',run(async()=>{if(!confirm('确定解除当前服主联机绑定并切回「单机／官方默认」吗？已下载的客户端文件与个人设置会保留。'))return;await request('/api/owner-updates',{action:'configure',host:h.id,mode:'starter'});runtimeFingerprint='';await reload();await refreshRuntime();message('已解除服主绑定并切回「单机／官方默认」，已下载的客户端文件与个人设置已保留。');}),'ui-btn is-ghost')
   );
   ownerBody.append(element('p','当前目录正在跟随上方服主的联机配置自动同步。如需自己修改参数或制作私服内容，可切换为「服主 DIY」；如需换绑其他服主或恢复官方更新，可解除当前服主绑定。','muted'),actions);
   return;
  }
  const modes=element('select');modes.className='ui-input';modes.style.marginTop='12px';
  for(const [id,title]of [['starter','单机／官方默认：自动跟随官方 Mod 更新'],['owner','服主 DIY：自己管理 Mod、修改配置或发布私服内容'],...(h.role==='client'&&h.mode!=='owner'?[['player','联机玩家：跟随上方绑定的服主配置更新']]:[])]){const o=element('option',title);o.value=id;modes.append(o);}
  modes.value=h.mode;ownerBody.append(modes,element('p',h.role==='client'&&h.mode==='owner'?'当前处于「服主 DIY」模式，官方框架更新不会自动覆盖这个目录；切回「单机／官方默认」不会删改现有文件。如需改为「联机玩家」跟随其他服主配置，请先保存为「单机／官方默认」，上方「玩家联机同步」卡片即会显示绑定入口。':'选择「服主 DIY」或「联机玩家」后，官方框架更新不会自动覆盖这个目录；切回「单机／官方默认」不会删改现有文件。','muted'));
  ownerBody.append(button('保存模式',run(async()=>{if(modes.value==='player'){message('请在上方「玩家联机同步：安装并跟随服主配置」卡片中粘贴服主配置地址或选择离线文件。');return;}await request('/api/owner-updates',{action:'configure',host:h.id,mode:modes.value});await reload();await refreshRuntime();message('目录维护模式已保存。');}),'ui-btn is-blue'));
  if(h.mode==='owner'){
   const review=element('div');ownerBody.append(element('h3','检查并采用官方框架组件（可选）'),element('p','先在上方「检查更新」，再点此预览官方框架的新增或改动内容。只安装你勾选的组件，不会覆盖你已保存的设置。','muted'),button('预览官方框架差异',run(async()=>{
    const plan=await request('/api/updates',{action:'runtime_plan',host:h.id});review.replaceChildren();const selected=new Set();
    const apply=button('安装所选组件',run(async()=>{const r=await request('/api/updates',{action:'adopt',host:h.id,components:[...selected],digest:plan.digest});message(r.status==='waiting'?'请先关闭对应的游戏或服务端程序，再重新安装。':'已安装所选官方框架组件。');await reload();}),'ui-btn is-primary');apply.disabled=true;
    for(const c of plan.components){const details=element('details'),summary=element('summary'),box=element('input');box.type='checkbox';box.onchange=()=>{box.checked?selected.add(c.id):selected.delete(c.id);apply.disabled=!selected.size;};summary.append(box,document.createTextNode(' '+c.title+' · '+c.files.length+' 个文件'));details.append(summary,element('pre',c.files.join('\n')));review.append(details);}
    if(!plan.components.length)review.append(element('p','当前目录与官方框架完全一致，没有需要更新的组件。','muted'));else review.append(apply);
   }),'ui-btn is-blue'),review);
   if(h.role==='client'){
    const pub=h.profile_publication||{};
    const profileDirectory=field('配置档导出／发布目录（请填客户端之外的文件夹）',pub.directory||''),profileFeeds=field('玩家读取配置档的地址（HTTPS、Git 或本地路径，每行一个）',(pub.feeds||[]).join('\n'),true),profileRemote=field('Git 推送地址（可选；只导出到本地文件夹可留空）',pub.git_remote||''),profileBranch=field('Git 分支名称',pub.branch||'content'),profileExtras=field('额外随包分发的客户端相对路径（可选，每行一个，如 sprs/custom）',(pub.extras||[]).join('\n'),true);
    ownerBody.append(element('h3','发布服主配置与内容（推荐：日常更新机体、扭蛋、素材与参数）'),element('p','导出或推送当前客户端的 Mod 配置、共享参数与自定义资源（不含原版游戏本体、数据库、账号密码或本机私人插件）。玩家只要粘贴配置地址即可同步。','muted'),profileDirectory.wrap,profileFeeds.wrap,profileRemote.wrap,profileBranch.wrap,profileExtras.wrap,button('保存并生成玩家配置档',run(async()=>{const result=await request('/api/client-updates',{action:'profile_publish',host:h.id,directory:profileDirectory.input.value.trim(),feeds:lines(profileFeeds.input.value),extras:lines(profileExtras.input.value),git_remote:profileRemote.input.value.trim(),branch:profileBranch.input.value.trim()});message('已生成玩家配置第 '+result.revision+' 版（共 '+result.files+' 个内容文件，官方框架 '+result.framework+'）。');}),'ui-btn is-primary'));
    const progDetails=element('details');progDetails.style.marginTop='16px';
    progDetails.open=Boolean(pub.programme_directory||(h.owner_mods||[]).length);
    progDetails.append(element('summary','高级：发布自编译客户端补丁 DLL（本服程序包）'));
    progDetails.append(element('p','提示：大多数服主不需要这一步，直接用上面「发布服主配置与内容」即可。只有当你自己编译了本服专属客户端 DLL（放在 sdgo/owner-mods 下）时，才需要单独发布本服程序包。','muted'));
    const programmeDirectory=field('本服程序包导出目录（请填客户端之外的文件夹）',pub.programme_directory||''),programmeFeeds=field('本服程序包下载地址（每行一个）',(pub.programme_feeds||[]).join('\n'),true),programmeRemote=field('本服程序包 Git 推送地址（可选）',pub.programme_git_remote||''),programmeBranch=field('本服程序包 Git 分支',pub.programme_branch||'owner-runtime/beta');
    const programmeChoices=element('div'),programmeSelected=new Set((pub.programme_mods||[]).filter(id=>(h.owner_mods||[]).some(m=>m.id===id)));
    for(const mod of h.owner_mods||[]){const check=element('input');check.type='checkbox';check.checked=programmeSelected.has(mod.id);check.onchange=()=>check.checked?programmeSelected.add(mod.id):programmeSelected.delete(mod.id);const label=element('label');label.style.display='block';label.append(check,document.createTextNode(' '+mod.title+' · '+mod.version));programmeChoices.append(label);}
    if(!(h.owner_mods||[]).length)programmeChoices.append(element('p','当前客户端尚未安装自编译补丁（sdgo/owner-mods）。大多数服主可直接跳过此处。','muted'));
    if(h.owner_mods_error)programmeChoices.append(element('p',h.owner_mods_error,'error'));
    const programmeChannel=element('select');programmeChannel.className='ui-input';for(const name of ['beta','stable']){const option=element('option',name==='beta'?'本服测试版':'本服正式版');option.value=name;programmeChannel.append(option);}programmeChannel.value=pub.owner_programme?.channel||'beta';
    progDetails.append(programmeDirectory.wrap,programmeFeeds.wrap,programmeRemote.wrap,programmeBranch.wrap,programmeChoices,programmeChannel,button('保存并发布本服程序包',run(async()=>{const result=await request('/api/client-updates',{action:'programme_publish',host:h.id,directory:programmeDirectory.input.value.trim(),feeds:lines(programmeFeeds.input.value),mods:[...programmeSelected],channel:programmeChannel.value,git_remote:programmeRemote.input.value.trim(),branch:programmeBranch.input.value.trim()});message('已生成本服程序包第 '+result.revision+' 版（配套官方框架 '+result.framework+'），请继续在上方生成玩家配置档。');}),'ui-btn is-blue'));
    ownerBody.append(progDetails);
    ownerBody.append(element('p','提示：在「服主 DIY」下对本机做的修改，只有再次发布配置档后才会推送给玩家。','muted'));
   }else{
    ownerBody.append(element('p','当前为服务端目录，已开启「服主 DIY」保护（官方更新不会自动覆盖本机服务端程序与配置）；如需生成玩家配置档或发布客户端更新包，请在上方切换到客户端目录。','muted'));
   }
  }
  resultNode=element('p',undefined,'muted');lastResult='';ownerBody.append(resultNode);result(h);
 }
 draw();
 const timer=setInterval(async()=>{if(disposed)return;try{const latest=await request('/api/owner-updates');result(latest.hosts.find(h=>h.id===chosen));}catch(e){if(resultNode)resultNode.textContent=e.message;}},2000);
 return ()=>{disposed=true;runtimeDisposed=true;clearInterval(timer);clearInterval(runtimeTimer);};
}
