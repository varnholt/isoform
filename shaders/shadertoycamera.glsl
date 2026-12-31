vec3 cameraPosition()
{
   float yaw = radians(CAMERA_YAW_DEGREES);
   float pitch = radians(CAMERA_PITCH_DEGREES);
   if (ORBIT_WITH_MOUSE && ((iMouse.x > 0.0) || (iMouse.y > 0.0)))
   {
      // the centre of the image keeps the exported view; dragging sideways turns, up and down tilts
      yaw += (iMouse.x / iResolution.x - 0.5) * 6.2831853;
      pitch += (iMouse.y / iResolution.y - 0.5) * 3.1415927;
   }
   // straight up or down the camera has no sideways direction
   pitch = clamp(pitch, -1.45, 1.45);
   if (AUTO_ROTATE)
   {
      yaw += 0.3 * iTime;
   }
   // yaw 0 looks from -Y towards +Y, like a front view; Z is up
   return CAMERA_TARGET + CAMERA_DISTANCE * vec3(sin(yaw) * cos(pitch), -cos(yaw) * cos(pitch), sin(pitch));
}
