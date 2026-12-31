mat3 jointRotation(vec3 degrees)
{
   vec3 r = radians(degrees);
   vec3 c = cos(r);
   vec3 s = sin(r);
   mat3 x = mat3(1.0, 0.0, 0.0, 0.0, c.x, s.x, 0.0, -s.x, c.x);
   mat3 y = mat3(c.y, 0.0, -s.y, 0.0, 1.0, 0.0, s.y, 0.0, c.y);
   mat3 z = mat3(c.z, s.z, 0.0, -s.z, c.z, 0.0, 0.0, 0.0, 1.0);
   return z * y * x;
}

mat4 inverseTransform(vec3 position, vec3 degrees, vec3 scale, float turn)
{
   mat3 rotation = jointRotation(degrees) * jointRotation(vec3(0.0, 0.0, turn));
   mat3 linear = mat3(1.0 / scale.x, 0.0, 0.0, 0.0, 1.0 / scale.y, 0.0, 0.0, 0.0, 1.0 / scale.z) * transpose(rotation);
   return mat4(vec4(linear[0], 0.0), vec4(linear[1], 0.0), vec4(linear[2], 0.0), vec4(-(linear * position), 1.0));
}

