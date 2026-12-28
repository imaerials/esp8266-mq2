#pragma once
#include <Arduino.h>

static const char PAGINA[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Detector de gas</title>
<style>
body{font-family:system-ui,sans-serif;max-width:420px;margin:0 auto;padding:20px;background:#f4f5f7;color:#1c1e21}
#estado{padding:24px 12px;border-radius:12px;text-align:center;font-size:1.6em;font-weight:700;background:#5b6470;color:#fff}
#estado.NORMAL{background:#1b7a3d}#estado.ALARMA{background:#c01818}
#detalle{min-height:3em}
dl{display:grid;grid-template-columns:1fr auto;gap:10px;background:#fff;padding:16px;border-radius:12px}
dd{margin:0;font-weight:700;text-align:right}
button{width:100%;padding:14px;margin:6px 0;border:1px solid #8a929c;border-radius:10px;background:#fff;color:#1c1e21;font-size:1em}
button:disabled{opacity:.45}
</style></head><body>
<h1>Detector de gas</h1>
<div id="estado" role="status">Cargando</div>
<p id="detalle"></p>
<dl>
<dt>Lectura (0 a 1023)</dt><dd id="lectura">-</dd>
<dt>M&aacute;ximo registrado</dt><dd id="maximo">-</dd>
<dt>Cercan&iacute;a a la alarma</dt><dd id="nivel">-</dd>
</dl>
<button id="cal">Calibrar con aire limpio</button>
<button id="max">Reiniciar m&aacute;ximo</button>
<button id="wifi">Cambiar WiFi</button>
<p id="aviso" role="status"></p>
<p><small>Proyecto casero: no reemplaza a un detector certificado.</small></p>
<script>
const $=id=>document.getElementById(id);
const T={SIN_SENSOR:['Sin sensor','Lectura demasiado baja: revisá el cableado.'],
PRECALENTANDO:['Precalentando','La alarma todavía no está activa.'],
SIN_CALIBRAR:['Sin calibrar','La alarma no está activa. Calibrá con aire limpio después de 24 a 48 horas encendido.'],
CALIBRANDO:['Calibrando','Tarda 30 segundos. La alarma no está activa.'],
NORMAL:['Normal','Midiendo, sin gas detectado.'],
ALARMA:['ALARMA: GAS','Ventilá, cerrá la llave de gas y no toques interruptores.']};
async function leer(){
  try{
    const c=new AbortController(),t=setTimeout(()=>c.abort(),4000);
    const d=await(await fetch('/estado',{signal:c.signal})).json();clearTimeout(t);
    $('estado').className=d.estado;
    $('estado').textContent=T[d.estado][0];
    $('detalle').textContent=T[d.estado][1]+(d.aviso?' '+d.aviso:'');
    $('lectura').textContent=d.lectura;
    $('maximo').textContent=d.maximo||'-';
    $('nivel').textContent=d.nivel<0?'-':d.nivel+' %';
    $('cal').disabled=!['SIN_CALIBRAR','NORMAL','ALARMA'].includes(d.estado);
  }catch(e){
    $('estado').className='';$('estado').textContent='Sin conexión';
    $('detalle').textContent='No puedo leer la placa: estos datos pueden ser viejos.';
  }
  setTimeout(leer,1000);
}
async function enviar(ruta){
  try{const r=await fetch(ruta,{method:'POST',headers:{'X-Detector':'1'}});$('aviso').textContent=await r.text();}
  catch(e){$('aviso').textContent='No se pudo enviar el pedido.';}
}
$('cal').onclick=()=>confirm('¿El aire está limpio y el sensor lleva al menos 24 horas encendido?')&&enviar('/calibrar');
$('max').onclick=()=>enviar('/reiniciar-maximo');
$('wifi').onclick=()=>confirm('Se va a abrir la red de configuración gas-sensor durante 3 minutos. ¿Seguimos?')&&enviar('/wifi');
leer();
</script></body></html>)HTML";
