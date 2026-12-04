#version 430 core
layout(binding = 3) uniform sampler2DArray skies;
uniform vec3 rightAxis, upAxis, frontAxis;
uniform vec3 moonDirection;
uniform vec2 resolution, projection, skyWeather;
uniform vec3 skyWeights, skyAngles;
layout(location = 0) out vec4 color;
layout(location = 1) out vec4 ambientLight;
layout(location = 2) out vec4 directFireLight;

void main() {
    ambientLight = vec4(0.0);
    directFireLight = vec4(0.0);
    vec2 screen = (gl_FragCoord.xy / resolution * 2.0 - 1.0) / projection;
    vec3 rd = normalize(frontAxis + rightAxis * screen.x + upAxis * screen.y);
    float azimuth = atan(rd.z, rd.x) / 6.2831853 + .5;
    float elevation = acos(clamp(rd.y, -1.0, 1.0)) / 3.14159265;
    vec3 clearSky = vec3(0.0);
    for (int i = 0; i < 3; ++i) {
        if (skyWeights[i] > .001) {
            vec3 photo = texture(skies, vec3(azimuth + skyAngles[i] / 6.2831853, elevation, float(i))).rgb;
            if (i == 1) {
                float lowSky = exp(-max(rd.y - .15, 0.0) * 5.2);
                float towardSunset = pow(max(0.0, dot(rd, moonDirection)), 4.8);
                float warmBand = lowSky * (.10 + .90 * towardSunset);
                float cloudLight = smoothstep(.075, .33, dot(photo, vec3(.2126, .7152, .0722)));
                photo *= mix(vec3(.71, .88, 1.22),
                             mix(vec3(1.79, .64, .56), vec3(2.67, .87, .27), cloudLight), warmBand);
                float horizon = exp(-max(rd.y - .082, 0.0) * 10.2);
                photo += vec3(.52, .133, .025) * horizon * towardSunset;
            }
            clearSky += photo * skyWeights[i];
        }
    }
    vec3 overcast = texture(skies, vec3(azimuth, elevation, 3.0)).rgb;
    vec3 cloudTint = skyWeights.x * vec3(.92, .97, 1.00)
                   + skyWeights.y * vec3(.55, .41, .33)
                   + skyWeights.z * vec3(.035, .041, .062);
    float horizon = 1.0 - smoothstep(.03, .36, rd.y);
    overcast *= cloudTint * (1.0 - skyWeather.y * (.21 + .14 * horizon));
    color = vec4(mix(clearSky, overcast, skyWeather.x), 1.0);
}
