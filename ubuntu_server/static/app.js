// V4.1 浏览器端：每 3 秒从 Flask 读取 JSON，然后更新卡片、曲线和历史表。
// 不直接连接 RS485 或 MySQL；Web 只访问 HTTP API。
const $ = id => document.getElementById(id);
const state = { device: 'imx6ull_01', count: 180 };

function escapeHtml(v) { return String(v ?? '—').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c])); }

function paintLine(canvas, records, field, stroke) {
  const bounds = canvas.getBoundingClientRect();
  const dpr = Math.min(window.devicePixelRatio || 1, 2);
  const w = Math.max(240, bounds.width || 450), h = 220;
  canvas.width = Math.round(w*dpr); canvas.height = Math.round(h*dpr);
  const ctx = canvas.getContext('2d'); ctx.scale(dpr,dpr);
  const left=39,right=14,top=16,bottom=28, cw=w-left-right,ch=h-top-bottom;
  ctx.clearRect(0,0,w,h);
  const vals = records.map(r=>Number(r[field])).filter(Number.isFinite);
  ctx.font='11px sans-serif'; ctx.fillStyle='#859bb4';
  if (!vals.length) { ctx.fillText('尚无可用的历史数据',w/2-65,h/2); return; }
  let min=Math.min(...vals), max=Math.max(...vals);
  if(max-min<0.5){min-=0.5;max+=0.5}else{const pad=(max-min)*.16;min-=pad;max+=pad}
  ctx.strokeStyle='#2b4055'; ctx.lineWidth=1;
  for(let i=0;i<=4;i++){
    const y=top+i*ch/4; ctx.beginPath();ctx.moveTo(left,y);ctx.lineTo(w-right,y);ctx.stroke();
    ctx.fillText((max-i*(max-min)/4).toFixed(1),2,y+4);
  }
  ctx.fillStyle='#8197ad';
  const a=records[0], b=records[records.length-1];
  ctx.fillText((a.sample_time||a.receive_time||'').slice(11,16),left,h-7);
  ctx.textAlign='right';ctx.fillText((b.sample_time||b.receive_time||'').slice(11,16),w-right,h-7);ctx.textAlign='left';
  ctx.beginPath(); ctx.strokeStyle=stroke;ctx.lineWidth=2.6;ctx.lineCap='round';ctx.lineJoin='round';
  records.forEach((r,i)=>{
    const x=left+cw*(records.length===1?0.5:i/(records.length-1));
    const y=top+ch*(max-Number(r[field]))/(max-min);
    i===0?ctx.moveTo(x,y):ctx.lineTo(x,y);
  });ctx.stroke();
}

async function loadDevices(){
  try {
    const res=await fetch('/api/devices'); if(!res.ok)return;
    const values=await res.json(); if(!values.length)return;
    const sel=$('device');sel.innerHTML=values.map(v=>`<option value="${escapeHtml(v.device_id)}">${escapeHtml(v.device_id)}</option>`).join('');
    if(!values.some(v=>v.device_id===state.device))state.device=values[0].device_id;
    sel.value=state.device;
  } catch(_){}
}

async function refresh(){
  const qs='?device='+encodeURIComponent(state.device);
  try{
    const [statsResp,dataResp] = await Promise.all([
      fetch('/api/stats'+qs,{cache:'no-store'}),
      fetch('/api/readings'+qs+'&limit='+state.count,{cache:'no-store'})
    ]);
    if (!statsResp.ok||!dataResp.ok) throw new Error('无法读取服务器数据库');
    const s=await statsResp.json(), list=await dataResp.json();
    $('total').textContent=s.total.toLocaleString('zh-CN');
    $('temperature').textContent=s.latest?s.latest.temperature.toFixed(1):'--.-';
    $('humidity').textContent=s.latest?s.latest.humidity.toFixed(1):'--.-';
    $('seq').textContent=s.latest?s.latest.seq:'—';
    $('latest_time').textContent=s.latest?('服务器接收：'+s.latest.receive_time):'等待新数据';
    $('health').textContent=s.online?'设备在线（推断）':'设备离线 / 无近期上传';
    $('health').className='state '+(s.online?'online':'offline');
    $('refresh').textContent='页面更新时间：'+new Date().toLocaleTimeString('zh-CN',{hour12:false});
    paintLine($('temp_chart'),list,'temperature','#f7a65d');
    paintLine($('hum_chart'),list,'humidity','#3dc4dc');
    $('rows').innerHTML=[...list].reverse().slice(0,20).map(r=>`<tr><td>${r.seq}</td><td>${escapeHtml(r.sample_time)}</td><td>${escapeHtml(r.receive_time)}</td><td>${r.temperature.toFixed(1)} ℃</td><td>${r.humidity.toFixed(1)} %</td></tr>`).join('')||'<tr><td colspan="5" class="empty">暂无记录</td></tr>';
    $('message').textContent=`已连接 Ubuntu MySQL，显示设备 ${s.device_id} 的真实历史数据。采集时间为空代表旧 V3 没有上传原始采样时间。`;
  }catch(err){$('health').textContent='Web/数据库连接异常';$('health').className='state offline';$('message').textContent=String(err)}
}
$('device').addEventListener('change',e=>{state.device=e.target.value;refresh()});
$('count').addEventListener('change',e=>{state.count=Number(e.target.value);refresh()});
window.addEventListener('resize',()=>refresh());
loadDevices().then(refresh);
setInterval(refresh,3000);
setInterval(loadDevices,30000);
