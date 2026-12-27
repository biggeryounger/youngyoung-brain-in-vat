// Coordinates are top-left pixels in the 64 × 64 effect layer.
function bubblePositions(kind,t){
 const tau=2*Math.PI
 if(kind==='ambient'){
  return [[19,46,9,14+9*Math.sin(tau*1.25*t-1),64-73*t]]
 }
 if(kind==='second'){
  return [[25,39,7,54+5*Math.sin(tau*1.55*t+1),64-71*t]]
 }
 // Crop, release phase, travel time, starting column and lateral excursion.
 return [
  [37,21,4,0,.85,37,1.5],
  [33,26,4,.06,.81,28,2],
  [29,31,6,.10,.76,33,3],
  [25,39,7,.17,.70,23,5],
  [19,46,9,.22,.64,28,7]
 ].map(([sx,sy,d,delay,duration,x,amplitude],i)=>{
  const u=Math.max(0,Math.min(1,(t-delay)/duration))
  // Short acceleration after release, followed by nearly steady rise.
  const rise=(u-.065*(1-Math.exp(-u/.065)))/.935
  const drift=amplitude*Math.sin(tau*(1.1+.09*i)*u+i*1.7)
  return [sx,sy,d,x+drift,64-(64+d)*rise]
 })
}
