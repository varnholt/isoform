// @node deck_metal
// @name Deck Metal Parts
// @category Masks
// @order 150
// Metal inside the USB-C port and the headphone jack on the top edge
float mask(SurfaceInfo info)
{
   vec3 p = info.local;
   // USB-C slot
   vec2 u = p.xz - vec2(51.2, -8.6);
   float usb = max(abs(u.x) - 4.45, abs(u.y) - 1.45);
   float usbMask = smoothstep(0.05, -0.05, usb) * smoothstep(56.2, 57.2, p.y) * smoothstep(58.0, 57.7, p.y);
   // headphone jack
   float jack = length(p.xz - vec2(76.75, -8.6)) - 3.4;
   float jackMask = smoothstep(0.05, -0.05, jack) * smoothstep(56.2, 57.2, p.y) * smoothstep(58.1, 57.8, p.y);
   return clamp(max(usbMask, jackMask), 0.0, 1.0);
}
