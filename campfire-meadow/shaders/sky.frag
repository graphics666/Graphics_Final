#version 430 core
layout(binding = 3) uniform sampler2DArray skies;
uniform vec3 rightAxis, upAxis, frontAxis;
uniform vec3 sunDirection, moonDirection;
uniform vec2 resolution, projection, skyWeather;
uniform vec3 skyWeights, skyAngles, duskSky, stormTint;
layout(location = 0) out vec4 color;
layout(location = 1) out vec4 ambientLight;
layout(location = 2) out vec4 directFireLight;

vec3 sunsetDirection(vec3 ray) {
    vec3 axis = normalize(cross(vec3(0.0, 1.0, 0.0), sunDirection));
    float c = cos(duskSky.z), s = sin(duskSky.z);
    // Rotate the photograph with the setting sun, including the cloud field.
    return ray * c + cross(axis, ray) * s + axis * dot(axis, ray) * (1.0 - c);
}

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
            vec2 coord = vec2(azimuth + skyAngles[i] / 6.2831853, elevation);
            if (i == 1) {
                vec3 d = sunsetDirection(rd);
                coord = vec2(.5 + (atan(d.z, d.x) + skyAngles.y) / 6.2831853,
                             acos(clamp(d.y, -1.0, 1.0)) / 3.14159265);
            }
            vec3 photo = texture(skies, vec3(coord, float(i))).rgb;
            if (i == 0) {
                // Separate neutral cloud highlights from the blue sky. Keep
                // the low horizon pale where the optical path is longest.
                float blue = (photo.b - photo.r) / max(photo.b + photo.r, .001);
                float sky = smoothstep(.08, .35, blue) * smoothstep(.01, .55, rd.y);
                photo *= mix(vec3(1.55, 1.62, 1.69), vec3(.64, 1.22, 1.95), sky);
            }
            if (i == 2) {
                // The HDR panorama includes a clipped core and a broad camera
                // flare. Compress just that halo before the bloom pass.
                float angle = length(rd - moonDirection);
                float halo = 1.0 - smoothstep(.012, .37, angle);
                float luminance = dot(photo, vec3(.2126,.7152,.0722));
                photo *= vec3(1.0, 1.12, 1.38) / (1.0 + halo * (1.8 + 7.8 * luminance));
                float edge = max(.00045, fwidth(angle) * .75);
                float disc = 1.0 - smoothstep(.0057-edge, .0057+edge, angle);
                photo = mix(photo, vec3(1.04, 1.10, 1.14), disc);
            }
            if (i == 1) {
                float lowSky = exp(-max(rd.y - .15, 0.0) * 5.2);
                float towardSunset = pow(max(0.0, dot(rd, sunDirection)), 4.8);
                float warmBand = lowSky * (.10 + .90 * towardSunset);
                float cloudLight = smoothstep(.075, .33, dot(photo, vec3(.2126, .7152, .0722)));
                photo *= mix(vec3(.71, .88, 1.22),
                             mix(vec3(1.79, .64, .56), vec3(2.67, .87, .27), cloudLight), warmBand);
                float horizon = exp(-max(rd.y - .082, 0.0) * 10.2);
                photo += vec3(.52, .133, .025) * horizon * towardSunset;
                if (duskSky.x > .001) {
                    vec3 afterglow = texture(skies, vec3(azimuth + duskSky.y / 6.2831853, elevation, 4.0)).rgb;
                    photo = mix(photo, afterglow, duskSky.x);
                }
            }
            clearSky += photo * skyWeights[i];
        }
    }
    vec3 overcast = texture(skies, vec3(azimuth, elevation, 3.0)).rgb;
    float horizon = 1.0 - smoothstep(.03, .36, rd.y);
    overcast *= stormTint * (1.0 - skyWeather.y * (.21 + .14 * horizon));
    color = vec4(mix(clearSky, overcast, skyWeather.x), 1.0);
}
