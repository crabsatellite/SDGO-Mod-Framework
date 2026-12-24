import {e} from '/panel_helpers.js';

const definitions={
 kind:['场景类型',{outdoor:'露天地面',indoor:'室内',submerged:'水下基地',space:'宇宙',desert:'沙漠',polar:'雪地',city:'夜间都市'}],
 sky:['天空',{auto:'自动补全天空',native:'原版天空',dynamic:'动态天空',custom:'自定义全景图'}],
 hour:['时段',{auto:'跟随地图',random:'每局随机',dawn:'清晨',day:'白天',dusk:'黄昏',night:'夜间'}],
 weather:['天气',{auto:'自动匹配',native:'仅原版',random:'每局随机',clear:'晴朗',cloudy:'多云',rain:'雨天',snow:'飘雪',fog:'浓雾',dust:'沙尘'}],
 dynamic:['局内天气变化',{off:'保持开局天气',on:'逐渐切换'}],
 interval:['切换间隔',30,900,15,' 秒'],chance:['降水概率',0,100,5],
 sun:['主光亮度',0,200,5],ambient:['环境亮度',10,200,5],
 shadows:['阴影质量',{high:'精细',low:'标准',off:'关闭投影'}],
 clouds:['云量',0,180,5],height:['云层高度',40,250,5],speed:['云层速度',0,300,5],
 reflection:['反射强度',0,150,5],waves:['水面波纹',0,200,5],wet:['地面积水',0,150,5],
 rainVolume:['雨声',0,100,1],windVolume:['风声',0,100,1],waterVolume:['水声',0,100,1],
};
const groups=[
 ['天空与天气',['kind','sky','hour','weather','dynamic','interval','chance']],
 ['光照与云层',['sun','ambient','shadows','clouds','height','speed']],
 ['水面与声音',['reflection','waves','wet','rainVolume','windVolume','waterVolume']],
];
const names={rainVolume:'rain',windVolume:'wind',waterVolume:'water'};
function optionList(values,current,label){
 const select=e('select');select.setAttribute('aria-label',label);
 for(const [key,text] of Object.entries(values))select.add(new Option(text,key));
 select.value=current;return select;
}
function btn(title,action,kind=''){
 const item=e('button',title,'ui-btn '+kind);
 item.type='button';item.addEventListener('click',action);return item;
}
export async function mount(root,ctx){
 root.classList.add('weather-page');
 let model,client,scope='personal',key='',tab=0,filter='',draft,png='',busy=false,player,playing,enabled=true;
 let active=true;
 const api=(path,body)=>ctx.request('/api/'+path,body,body?'POST':'GET');
 const stop=()=>{if(player){player.pause();player.removeAttribute('src');player=null;}if(playing)playing.textContent='试听';playing=null;};
 const dirty=()=>model&&draft&&(png||JSON.stringify(draft)!==JSON.stringify(model[scope]));
 ctx.guard(()=>dirty()?'地图环境有未保存的更改。':'');
 function locked(value){busy=value;root.inert=value;root.setAttribute('aria-busy',String(value));}
 function perform(fn){return async()=>{if(busy)return;try{locked(true);await fn();}catch(error){ctx.message(error.message,true);}finally{locked(false);}};}
 function start(data){
  if(!active)return;
  model=data;stop();png='';root.replaceChildren();
  if(!data.hosts.length){root.append(e('p','请先在客户端安装「原生无边框显示」。','muted'));return;}
  client=data.hosts.find(h=>h.id===data.host);
  if(!client.owner)scope='personal';
  if(!model.maps.some(row=>row.key===key))key='';
  draft=structuredClone(data[scope]);draw();
 }
 async function load(host){
  const suffix=host?'?host='+encodeURIComponent(host):'';
  start(await api('environment'+suffix));
 }
 function fieldSet(){return key?(draft.maps[key]||{}):draft.global;}
 function selected(){return model.maps.find(row=>row.key===key);}
 function resolve(){
  const row=selected();
  let base={...model.defaults};
  if(row)Object.assign(base,{kind:row.kind},row.kind==='city'?{hour:'night'}:row.kind==='desert'?{chance:0}:row.kind==='polar'?{chance:55}:{},row.author);
  if(scope==='personal')Object.assign(base,model.owner.global,model.owner.maps[key],model.legacy);
  if(key)Object.assign(base,draft.global);
  return base;
 }
 function set(name,value){
  const current={...fieldSet()};
  if(value===''||value===undefined)delete current[name];else current[name]=value;
  if(key){if(Object.keys(current).length)draft.maps[key]=current;else delete draft.maps[key];}
  else draft.global=current;
  status();
 }
 function status(){
  root.querySelector('.we-save').disabled=!dirty()||!enabled;
  root.querySelector('.we-status').textContent=dirty()?'有未保存的更改':'已保存 · 重启游戏后生效';
  const selectedButton=root.querySelector('.we-map[aria-pressed="true"]');
  if(selectedButton)selectedButton.classList.toggle('we-modified',!!Object.keys(fieldSet()).length);
 }
 function draw(){
  stop();root.replaceChildren();
  const head=e('div',undefined,'we-controls');
  const hosts=optionList(Object.fromEntries(model.hosts.map(h=>[h.id,h.name])),model.host,'客户端');
  hosts.onchange=perform(async()=>{if(dirty()&&!confirm('切换客户端会放弃未保存的更改，继续吗？')){hosts.value=model.host;return;}
    try{await load(hosts.value);}catch(err){hosts.value=model.host;throw err;}});
  head.append(hosts);
  if(client.owner){
   const choice=optionList({personal:'我的偏好',owner:'服主默认值'},scope,'编辑范围');
   choice.onchange=()=>{if(dirty()&&!confirm('切换编辑范围会放弃未保存的更改，继续吗？')){choice.value=scope;return;}
    scope=choice.value;start(model);};head.append(choice);
  }
  enabled=model.available && model.maps.length>0;
  if(model.available)head.append(btn(model.enabled?'关闭战斗光影':'开启高画质光影',perform(async()=>{
   if(dirty())throw Error('请先保存或撤销当前更改。');
   await ctx.setLighting(model.host,!model.enabled);await load(model.host);ctx.message('已保存光影开关，重启游戏后生效。');
  }),model.enabled?'is-ghost':'is-primary'));
  head.append(btn('显示设置',()=>ctx.openSettings(model.host,'native_display'),'is-ghost'));
  root.append(head);
  if(!enabled){root.append(e('p',!model.available?'请先更新客户端的原生无边框显示。':'无法读取地图。请检查客户端原版资源与导入地图包。','we-note'));return;}
  const help=scope==='owner'?'服主设置在发布内容配置后供玩家使用。个人偏好优先。':'只保存在本机。逐图偏好优先于全局偏好，其次使用服主、地图作者和自动设置。';
  root.append(e('p',(model.enabled?'':'战斗光影当前关闭。')+help+(model.errors?' 有 '+model.errors+' 项地图资源未能识别。':''),'we-note'));
  const layout=e('div',undefined,'we-layout');
  const aside=e('div',undefined,'we-side ui-panel');
  const search=e('input');search.type='search';search.placeholder='搜索地图名称或编号';search.setAttribute('aria-label','搜索地图');search.value=filter;
  const list=e('div',undefined,'we-maps');
  aside.append(search,list);
  const editor=e('div',undefined,'we-editor ui-panel');
  layout.append(aside,editor);root.append(layout);
  const footer=e('div',undefined,'we-actions');
  footer.append(e('span','', 'we-status'),btn('撤销更改',()=>start(model),'is-ghost'),
   btn('保存设置',perform(async()=>{
     const body={host:model.host,scope,policy:draft,revision:model.revision};
     if(png)body.png=png;
     start(await api('environment',body));ctx.message('环境配置已保存，重新启动游戏后生效。');
   }),'is-primary we-save'));
  root.append(footer);
  function renderList(){
   const y=list.scrollTop;
   list.replaceChildren();
   function add(id,title,subtitle){
    const item=btn('',()=>{stop();key=id;renderList();edit();},'we-map');
    item.append(e('strong',title),e('small',subtitle));item.setAttribute('aria-pressed',String(id===key));
    item.classList.toggle('we-modified',!!Object.keys(id?(draft.maps[id]||{}):draft.global).length);
    list.append(item);
   }
   add('','全部地图','全局默认值');
   let count=0;
   for(const row of [...model.maps].sort((a,b)=>a.number-b.number)){
    const aliases=(row.variants||[]).join(' ');
    if(!(row.name+' '+aliases+' '+row.aliases.join(' ')+' '+row.number+' '+row.key).toLowerCase().includes(filter.trim().toLowerCase()))continue;
    add(row.key,row.name,'#'+row.number+' · '+(row.imported?'导入地图':definitions.kind[1][row.kind])+(row.aliases.length>1?' · 共用':''));count++;
   }
   if(!count)list.append(e('p','未找到匹配的地图','we-note'));list.scrollTop=y;
  }
  search.oninput=()=>{filter=search.value;renderList();};
  function edit(){
   editor.replaceChildren();
   const row=selected(),inherited=resolve(),activeValues=fieldSet(),v={...inherited,...activeValues};
   const protectedMap=row&&(row.kind==='space'||['indoor','space','submerged'].includes(v.kind));
   const top=e('div',undefined,'we-controls');
   top.append(e('h2',row?row.name:'全部地图'));
   const reset=btn(row?'恢复继承':'恢复全局默认',()=>{stop();if(key)delete draft.maps[key];else draft.global={};edit();renderList();},'is-ghost is-small');
   top.append(reset);editor.append(top);
   const summary=e('div',undefined,'we-info');
   const descriptions=row?[row.nativeSky?'原生天空':'无原生天空阶段',row.nativeWeather?'自带天气特效':'无自带天气',row.water+' 处水面']:[model.maps.length+' 组地形','原版与导入地图'];
   for(const part of descriptions)summary.append(e('span',part));editor.append(summary);
   if(row&&row.aliases.length>1)editor.append(e('p','共用地形 '+row.aliases.map(x=>'#'+x).join('、')+'。以上编号共用此设置。','we-note'));
   if(protectedMap)editor.append(e('p',row.kind==='space'?'保留宇宙背景，自动停用地面天气、水面和环境声。':'已保护室内或水下场景，不追加天空与降水。','we-note'));
   if(row&&scope==='personal'&&Object.keys(row.author).length)editor.append(e('p','此地图包含作者环境建议。','we-note'));
   const tabs=e('div',undefined,'we-tabs');
   for(const [i,[title]] of groups.entries()){
    const b=btn(title,()=>{stop();tab=i;edit();},'is-ghost');
    b.setAttribute('aria-pressed',String(i===tab));tabs.append(b);
   }
   editor.append(tabs);
   const fields=e('div',undefined,'we-fields');
   for(const name of groups[tab][1]){
    if(name==='kind'&&(!row||row.kind==='space'))continue;
    const [label,choices,high,step,unit]=definitions[name],line=e('div',undefined,'we-field');
    const blocked=protectedMap&&['sky','weather','chance','interval','dynamic','clouds','speed','height'].includes(name);
    const caption=e('div',label,'we-caption');
    if(typeof choices==='object'){
     const options={'':'继承 · '+choices[inherited[name]],...choices};
     const sel=optionList(options,activeValues[name]??'',label);
     sel.disabled=!!blocked;
     sel.onchange=()=>{set(name,sel.value);edit();};
     line.append(caption,sel);
    }else{
     const range=e('input');range.type='range';range.min=choices;range.max=high;range.step=step;range.value=v[name];range.setAttribute('aria-label',label);
     const value=e('output',v[name]+(unit||'%'));
     const restore=btn('继承',()=>{stop();set(name);edit();},'is-ghost is-small');
     restore.disabled=!(name in activeValues);restore.setAttribute('aria-label',label+'恢复继承');
     caption.append(value);
     const control=e('div',undefined,'we-range');
     control.append(range,restore);
     if(names[name]){
      const listen=btn('试听',perform(async()=>{
       if(player&&playing===listen){stop();return;}
       stop();
       const sound=new Audio('/api/providers/environment/api/sample?host='+encodeURIComponent(model.host)+'&track='+names[name]);
       player=sound;playing=listen;sound.volume=Number(range.value)/100;sound.onended=stop;
       try{await sound.play();listen.textContent='停止';}catch(err){stop();throw Error('试听失败，请检查已安装的音效文件。');}
      }),'is-small');
      listen.setAttribute('aria-label',label+'试听');control.append(listen);
     }
     range.disabled=!!blocked;
     range.oninput=()=>{set(name,Number(range.value));restore.disabled=false;value.textContent=range.value+(unit||'%');if(playing&&control.contains(playing))player.volume=Number(range.value)/100;};
     line.append(caption,control);
    }
    fields.append(line);
   }
   editor.append(fields);
   if(tab===0){
    editor.append(e('p','自动模式按地形选择天气。降水概率用于自动与随机选择，雪地对应降雪。启用局内变化后，选择的天气用于开局，每次切换渐变 12 秒。原生特效仍由游戏绘制。','we-note'));
    if(v.sky==='custom'&&!protectedMap){
     const picker=e('input');picker.type='file';picker.accept='image/png';picker.setAttribute('aria-label','选择全景图');
     const img=e('img');img.className='we-panorama';img.alt='全景图预览';
     if(png)img.src='data:image/png;base64,'+png;
     else if(model[scope+'Sky'])img.src='/api/providers/environment/api/sky?scope='+scope+'&host='+encodeURIComponent(model.host)+'&r='+model.revision;
     else img.hidden=true;
     picker.onchange=perform(async()=>{
      const f=picker.files[0];if(!f)return;
      if(f.size>10485760||f.type!=='image/png')throw Error('请选择不超过 10 MB 的 PNG 图片。');
      const data=await new Promise((resolve,reject)=>{const r=new FileReader();r.onload=()=>resolve(r.result);r.onerror=reject;r.readAsDataURL(f);});
      const check=new Image();check.src=data;await check.decode();
      if(check.width!==check.height*2||check.width<256||check.width>4096)throw Error('全景图需要 2:1 宽高比，宽度为 256–4096 像素。');
      png=data.split(',')[1];img.src=data;img.hidden=false;status();
     });
     editor.append(e('p','每个配置范围共用一张 2:1 PNG 全景图。宽度 256–4096 像素，最多 10 MB。'+(scope==='owner'?'请只发布有分发权的图片。':'个人图片不会随服主配置发布。'),'we-note'),picker,img);
    }
   }
   if(tab===2)editor.append(e('p','试听只播放单条素材。游戏内还会乘以环境总音量（当前 '+model.master+'%）和游戏音效音量，并根据位置与水深混音。','we-note'));
   status();
  }
  renderList();edit();
 }
 await load();
 if(active && model?.hosts?.some(h=>h.id===ctx.hostId) && model.host!==ctx.hostId)await load(ctx.hostId);
 return ()=>{active=false;stop();};
}
