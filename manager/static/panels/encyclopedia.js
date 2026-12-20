import {e} from '/panel_helpers.js';

const SVG_NS='http://www.w3.org/2000/svg';
const RADAR_VERTEX_ORDER=[2,4,1,3,5,0]; // Atk, Agi, HP, Def, Spec, Boost clockwise from top-left (240 deg)

function renderRadarSvg(radar){
 const wrap=e('div',undefined,'radar-box');
 const svg=document.createElementNS(SVG_NS,'svg');
 svg.setAttribute('viewBox','0 0 260 230');
 svg.setAttribute('class','encyclopedia-radar');
 const cx=130,cy=115,rMax=76;
 const point=(slot,frac)=>{
  const rad=((240+slot*60)*Math.PI)/180;
  return [cx+rMax*frac*Math.cos(rad),cy+rMax*frac*Math.sin(rad)];
 };
 for(const ring of [0.25,0.5,0.75,1]){
  const poly=document.createElementNS(SVG_NS,'polygon');
  const pts=RADAR_VERTEX_ORDER.map((_,i)=>point(i,ring).map(n=>n.toFixed(1)).join(',')).join(' ');
  poly.setAttribute('points',pts);
  poly.setAttribute('fill','none');
  poly.setAttribute('stroke','rgba(125,180,255,0.22)');
  poly.setAttribute('stroke-width','1');
  svg.append(poly);
 }
 RADAR_VERTEX_ORDER.forEach((_,i)=>{
  const [x,y]=point(i,1);
  const line=document.createElementNS(SVG_NS,'line');
  line.setAttribute('x1',cx);line.setAttribute('y1',cy);
  line.setAttribute('x2',x.toFixed(1));line.setAttribute('y2',y.toFixed(1));
  line.setAttribute('stroke','rgba(125,180,255,0.18)');
  line.setAttribute('stroke-width','1');
  svg.append(line);
 });
 const dataPts=RADAR_VERTEX_ORDER.map((axisIdx,slot)=>{
  const row=radar[axisIdx];
  const score=row&&row.score!==null&&row.score!==undefined?row.score:50;
  return point(slot,Math.max(0.05,Math.min(1,score/100))).map(n=>n.toFixed(1)).join(',');
 }).join(' ');
 const area=document.createElementNS(SVG_NS,'polygon');
 area.setAttribute('points',dataPts);
 area.setAttribute('fill','rgba(56,189,248,0.28)');
 area.setAttribute('stroke','#38bdf8');
 area.setAttribute('stroke-width','2');
 svg.append(area);
 RADAR_VERTEX_ORDER.forEach((axisIdx,slot)=>{
  const row=radar[axisIdx];
  const [lx,ly]=point(slot,1.24);
  const text=document.createElementNS(SVG_NS,'text');
  text.setAttribute('x',lx.toFixed(1));
  text.setAttribute('y',ly.toFixed(1));
  text.setAttribute('text-anchor','middle');
  text.setAttribute('dominant-baseline','middle');
  text.setAttribute('fill','currentColor');
  text.setAttribute('font-size','10');
  const scoreTxt=row&&row.score!==null?` ${row.score}`:'';
  text.textContent=(row?row.label:'')+scoreTxt;
  svg.append(text);
 });
 wrap.append(svg);
 return wrap;
}

export async function mount(root,ctx){
 const stateInfo=await ctx.request('/api/clients',undefined,'GET');
 const clients=stateInfo.clients||[];
 const accounts=stateInfo.accounts||[];

 const headCard=e('section',undefined,'manager-card');
 headCard.append(e('h2','机体、武器与多形态百科'),e('p','直接读取所选客户端原生 GDT 数据与已导入扩展目录，支持多形态切换、6 维雷达、武器原始数值与技能发动门槛查询（纯客户端只读解析，离线可用）。','muted'));
 if(!clients.length){
  headCard.append(e('p','请先在右上角「添加目录」添加一个包含 GPackData.zdx/zpk 的游戏客户端目录。','muted'));
  root.append(headCard);
  return;
 }

 const toolbar=e('div',undefined,'settings-grid');
 const clientSel=document.createElement('select'),acctSel=document.createElement('select');
 const rankSel=document.createElement('select'),attrSel=document.createElement('select'),ownedSel=document.createElement('select');
 const queryInput=document.createElement('input');
 queryInput.placeholder='机体、编号、武器或任务名…';
 for(const c of clients)clientSel.add(new Option(`${c.name} (${c.path})`,c.id));
 acctSel.add(new Option('全图鉴（不关联账号）',''));
 for(const a of accounts)acctSel.add(new Option(`${a.pilot} (#${a.account_number})`,String(a.account_number)));
 for(const [v,l] of [['','全部等级'],['S','S 级'],['A','A 级'],['B','B 级'],['C','C 级']])rankSel.add(new Option(l,v));
 for(const [v,l] of [['','全部属性'],['0','拳 (近战)'],['1','剪 (中距)'],['2','布 (远距)']])attrSel.add(new Option(l,v));
 for(const [v,l] of [['all','全部状态'],['favorite','仅收藏'],['multi','仅多形态'],['imported','仅扩展导入'],['owned','仅已拥有'],['unowned','仅未拥有']])ownedSel.add(new Option(l,v));
 const addFld=(label,el)=>{const l=e('label',undefined,'settings-field');l.append(e('span',label,'field-head'),el);toolbar.append(l);};
 addFld('客户端目录',clientSel);
 if(accounts.length)addFld('关联机库账号',acctSel);
 addFld('关键词',queryInput);addFld('等级',rankSel);addFld('属性',attrSel);addFld('筛选',ownedSel);
 headCard.append(toolbar);
 const statusLine=e('p','正在读取机体索引…','muted');
 headCard.append(statusLine);
 root.append(headCard);

 const split=e('div',undefined,'encyclopedia-split');
 split.style.display='grid';split.style.gridTemplateColumns='minmax(280px, 360px) minmax(0, 1fr)';split.style.gap='16px';
 const listCard=e('section',undefined,'manager-card'),detailCard=e('section',undefined,'manager-card');
 const listHost=e('div');listHost.style.maxHeight='680px';listHost.style.overflow='auto';
 listCard.append(listHost);
 detailCard.append(e('p','请从左侧列表选择一台机体查看详细参数、武器、技能与获得方式。','muted'));
 split.append(listCard,detailCard);
 root.append(split);

 let indexData={entries:[]};
 let activeUnitId=null;
 let indexRequest=0,detailRequest=0;
 let favorites=new Set(),names=new Map();
 let activeBlobUrl=null;

 const clearBlob=()=>{if(activeBlobUrl){URL.revokeObjectURL(activeBlobUrl);activeBlobUrl=null;}};

 const renderDetail=async(unitId,preferFormId=null)=>{
  const current=++detailRequest,host=clientSel.value;
  activeUnitId=unitId;
  clearBlob();
  detailCard.replaceChildren(e('p','正在读取机体详情…','muted'));
  const detail=await ctx.request(`/api/unit/${unitId}?host=${encodeURIComponent(clientSel.value)}`,undefined,'GET');
  if(current!==detailRequest)return;
  const forms=detail.forms||[];
  const form=forms.find(f=>f.id===(preferFormId||detail.selected_id))||forms[0];
  detailCard.replaceChildren();
  if(!form){detailCard.append(e('p','找不到该机体形态数据。','muted'));return;}

  if(forms.length>1){
   const tabs=e('div',undefined,'actions');
   forms.forEach((f,i)=>{
    const btn=e('button',`形态 ${i+1}: ${f.name} (#${f.id})`,f.id===form.id?'ui-btn is-primary is-small':'ui-btn is-ghost is-small');
    btn.type='button';btn.onclick=()=>renderDetail(detail.root_id,f.id);
    tabs.append(btn);
   });
   detailCard.append(tabs);
  }

  const hero=e('div');hero.style.display='flex';hero.style.flexWrap='wrap';hero.style.gap='16px';hero.style.alignItems='center';
  const portraitWrap=e('div');portraitWrap.style.width='96px';portraitWrap.style.height='96px';portraitWrap.style.flex='0 0 auto';
  const img=document.createElement('img');img.alt=form.name;img.style.width='96px';img.style.height='96px';img.style.objectFit='contain';
  try{
   const resp=await ctx.fetch(`/api/portrait/${form.id}?host=${encodeURIComponent(clientSel.value)}`);
   if(resp.ok){
    const blob=await resp.blob();
    if(current!==detailRequest)return;
    activeBlobUrl=URL.createObjectURL(blob);img.src=activeBlobUrl;portraitWrap.append(img);
   }
  }catch{}
  if(current!==detailRequest)return;
  const meta=e('div');meta.style.flex='1 1 220px';
  meta.append(
   e('h2',`${form.name} (#${form.id})`),
   e('p',`${form.english||''} · ${form.rank_label} 级 (${form.subgrade_label}) · ${form.attribute_label} · Cost ${form.battle_cost} · ${forms.length} 形态`,'muted')
  );
  const statLine=e('p',`HP ${form.hp} · 护盾 ${form.shield} (系数 ${form.shield_rate}%) · 攻击 ${form.striking_power} · 防御 ${form.defensive_power} · 推进 ${form.dash_level} · 机动 ${form.motive_power} · 索敌 ${form.sight}`);
  const favorite=e('button',favorites.has(detail.root_id)?'取消收藏':'收藏机体','ui-btn is-small');
  favorite.type='button';
  favorite.setAttribute('aria-pressed',String(favorites.has(detail.root_id)));
  favorite.onclick=async()=>{
   favorite.disabled=true;
   try{
    const result=await ctx.request('/api/favorite?host='+encodeURIComponent(host),
     {unit_id:detail.root_id,enabled:!favorites.has(detail.root_id)});
    if(host!==clientSel.value)return;
    favorites=new Set(result.favorites);
    favorite.textContent=favorites.has(detail.root_id)?'取消收藏':'收藏机体';
    favorite.setAttribute('aria-pressed',String(favorites.has(detail.root_id)));
    renderList();
   }catch(err){ctx.message(err.message,true);}finally{favorite.disabled=false;}
  };
  meta.append(favorite,statLine);
  hero.append(portraitWrap,meta,renderRadarSvg(form.radar||[]));
  detailCard.append(hero);

  detailCard.append(e('h3','推进与地形适应'));
  detailCard.append(e('p',`移动 ${form.move_level} / 步法 ${form.quick_step} / 追尾 ${form.tracking} / 气槽增量 ${form.booster_increase} 消耗 ${form.booster_decrease} 上限 ${form.booster_cap} · 地形 宇${form.terrain.space}/地${form.terrain.ground}/水${form.terrain.underwater}/沙${form.terrain.desert}/空${form.terrain.sky}`,'muted'));

  detailCard.append(e('h3','武器参数（GDT 原始数值）'));
  const wtable=document.createElement('table');wtable.className='data-table';
  const wtHead=document.createElement('thead'),whr=document.createElement('tr');
  for(const col of ['槽位','武器名','分类','威力','射程','弹药/装填','冷却/攻速','倒地(基/终)','连击','特性'])whr.append(e('th',col));
  wtHead.append(whr);wtable.append(wtHead);
  const wBody=document.createElement('tbody');
  for(const slot of form.weapons||[]){
   const tr=document.createElement('tr'),w=slot.data;
   if(!w){tr.append(e('td',slot.slot_label),e('td','—'),e('td',''),e('td',''),e('td',''),e('td',''),e('td',''),e('td',''),e('td',''),e('td',''));}
   else{
    const flags=[];if(w.pierce)flags.push(`穿透${w.pierce_rate||''}%`);if(w.moving_shot)flags.push('移动射击');if(w.special_feature)flags.push(`特性#${w.special_feature}`);
    tr.append(
     e('td',slot.slot_label),
     e('td',`${w.name} (#${w.id})`),
     e('td',`${w.range_label}/${w.hit_label}`),
     e('td',String(w.damage)),
     e('td',String(w.range)),
     e('td',`${w.ammo}/${w.reload_time}`),
     e('td',`${w.cool_time}/${w.attack_speed}`),
     e('td',`${w.stun_base}/${w.stun_final}`),
     e('td',String(w.max_combo)),
     e('td',flags.join(' · ')||'—')
    );
   }
   wBody.append(tr);
  }
  wtable.append(wBody);detailCard.append(wtable);

  detailCard.append(e('h3','技能详情'));
  for(const s of form.skills||[]){
   const sk=s.data;
   const row=e('p',sk?`${s.slot_label}: ${sk.name} (#${sk.id})`+(sk.hp_threshold!==null?` [耐久 <= ${sk.hp_threshold}%]`:'')+` — ${sk.description}`:`${s.slot_label}: 无`);
   detailCard.append(row);
  }

  detailCard.append(e('h3','获得途径'));
  const srcList=detail.sources||[];
  const quests=srcList.filter(s=>s.startsWith('任务'));
  const other=srcList.filter(s=>!s.startsWith('任务'));
  for(const task of quests)detailCard.append(e('p',task));
  if(other.length||!quests.length)detailCard.append(e('p',other.length?other.join(' ｜ '):'当前客户端未记录任务、商城、扭蛋或设计图来源。','muted'));

  const formIds=new Set(forms.map(f=>f.id));
  const labels={activity:'活动扭蛋机',custom:'自定义扭蛋机',fixed:'普通扭蛋机'};
  const rate=(count,total)=>(count*100/total).toLocaleString('zh-CN',{maximumFractionDigits:5})+'%';
  for(const pool of detail.pools||[]){
   const group=e('details');
   const units=pool.units,number=pool.display_number?pool.display_number+' 号':'';
   const hit=units.filter(r=>formIds.has(r.unit_id)).reduce((s,r)=>s+r.count,0);
   const title=[labels[pool.kind],number,pool.name,pool.total?'本机体占比 '+rate(hit,pool.total):'可选机体'].filter(Boolean);
   group.append(e('summary',title.join(' · ')));
   group.append(e('p',pool.total?'按完整奖池的配置权重计算，包含非机体奖励。实际下一抽受抽取规则影响。':'自定义机的出货取决于所选机体、槽位和里程。','muted'));
   const rows=e('div');rows.style.maxHeight='280px';rows.style.overflowY='auto';
   const renderRows=filter=>{
    rows.replaceChildren();
    let shown=0;
    for(const row of units){
     const name=(names.get(row.unit_id)||'机体')+' (#'+row.unit_id+')';
     if(!name.toLowerCase().includes(filter))continue;
     const line=e('p');
     line.append(e(formIds.has(row.unit_id)?'strong':'span',name));
     if(pool.total)line.append(e('span',' · '+rate(row.count,pool.total)));
     rows.append(line);shown++;
    }
    if(!shown)rows.append(e('p','未找到匹配机体。','muted'));
   };
   if(units.length>10){
    const input=document.createElement('input');input.placeholder='在此奖池搜索机体';
    input.oninput=()=>renderRows(input.value.trim().toLowerCase());group.append(input);
   }
   group.append(rows);
   group.ontoggle=()=>{if(group.open&&!rows.childElementCount)renderRows('');};
   detailCard.append(group);
  }

  if((detail.blueprints||[]).length){
   detailCard.append(e('h3','关联设计图配方'));
   for(const bp of detail.blueprints){
    const mats=(bp.materials||[]).map(m=>`${m.name}(#${m.unit_id}, Lv${m.min_level})`).join(' + ');
    detailCard.append(e('p',`${bp.name} (#${bp.id}) · 等级要求 ${bp.min_player_level} · 返还 ${bp.repay_point} GB：${mats}`));
   }
  }
 };

 const renderList=()=>{
  const q=queryInput.value.trim().toLowerCase(),rk=rankSel.value,at=attrSel.value,ow=ownedSel.value;
  const filtered=(indexData.entries||[]).filter(item=>{
   if(rk&&item.rank_label!==rk)return false;
   if(at!==''&&String(item.attribute)!==at)return false;
   if(ow==='favorite'&&!favorites.has(item.id))return false;
   if(ow==='multi'&&item.form_count<2)return false;
   if(ow==='imported'&&!item.imported)return false;
   if(ow==='owned'&&!item.owned)return false;
   if(ow==='unowned'&&item.owned!==false)return false;
   if(q){
    const hay=[String(item.id),item.name,item.english,...(item.forms||[]).map(String),...(item.form_names||[]),...(item.form_english||[]),...(item.weapon_names||[]),...(item.weapon_types||[]),...(item.sources||[]).filter(s=>s.startsWith('任务'))].join('\n').toLowerCase();
    if(!hay.includes(q))return false;
   }
   return true;
  });
  statusLine.textContent=`共加载 ${indexData.total_units||0} 台形态（${indexData.total_roots||0} 台图鉴根机体），当前匹配 ${filtered.length} 台`;
  listHost.replaceChildren();
  let shown=0;
  const more=e('button','加载更多','ui-btn is-small');
  more.type='button';
  const appendBatch=()=>{
  more.remove();
  for(const item of filtered.slice(shown,shown+200)){
   const btn=e('button',`${favorites.has(item.id)?'★ ':''}${item.name} (#${item.id}) · ${item.rank_label} · ${item.attribute_label}${item.form_count>1?` · ${item.form_count}形态`:''}${item.owned?' · 已拥有':''}`,item.id===activeUnitId?'ui-btn is-primary is-small':'ui-btn is-ghost is-small');
   btn.type='button';btn.style.display='block';btn.style.width='100%';btn.style.textAlign='left';btn.style.marginBottom='4px';
   btn.onclick=()=>renderDetail(item.id).then(renderList);
   listHost.append(btn);
  }
  shown+=200;
  if(filtered.length>shown)listHost.append(more);
  };
  more.onclick=appendBatch;
  appendBatch();
 };

 const loadIndex=async()=>{
  const current=++indexRequest;
  ++detailRequest;clearBlob();activeUnitId=null;
  indexData={entries:[]};listHost.replaceChildren();
  detailCard.replaceChildren(e('p','请选择一台机体。','muted'));
  const qs=new URLSearchParams({host:clientSel.value});
  if(acctSel.value)qs.set('account',acctSel.value);
  const data=await ctx.request('/api/index?'+qs.toString(),undefined,'GET');
  if(current!==indexRequest)return;
  indexData=data;favorites=new Set(data.favorites);names=new Map();
  for(const unit of data.entries){
   names.set(unit.id,unit.name);
   unit.forms.forEach((id,i)=>names.set(id,unit.form_names[i]||unit.name));
  }
  renderList();
 };

 for(const el of [queryInput,rankSel,attrSel,ownedSel])el.addEventListener('input',renderList);
 clientSel.addEventListener('change',()=>loadIndex().catch(err=>ctx.message(err.message,true)));
 acctSel.addEventListener('change',()=>loadIndex().catch(err=>ctx.message(err.message,true)));
 await loadIndex();
 return ()=>{++indexRequest;++detailRequest;clearBlob();};
}
