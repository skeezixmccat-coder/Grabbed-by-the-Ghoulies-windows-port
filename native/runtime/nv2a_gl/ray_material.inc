// SPDX-License-Identifier: GPL-2.0-only
// The D4 shader generator has already decoded the guest register combiners.
// Evaluate the diffuse texture path at the transformed vertices too. This is
// a low-frequency outgoing colour estimate, including the game's light maps
// and animated combiner constants. No screen lookup is needed at a ray hit.
namespace gh_rt {
static std::string withMaterial(std::string vs, const std::string& ps) {
    const size_t main=vs.find("void main()"), last=vs.rfind('}');
    if (main==vs.npos || last==vs.npos) return vs;
    std::string decl="out vec3 rtPaint;\n";
    std::string result="\n  rtPaint = vec3(0.0);\n";
    const size_t first=ps.find("vec4 pD0 = vtx.D0"), end=ps.find("fragColor = r0;");
    if (first<end && end!=ps.npos && ps.find("textureProj(texSamp0, pT0.xyw)")!=ps.npos &&
        ps.find("discard",first)>end && ps.find("gl_",first)>end && ps.find("texScale")==ps.npos &&
        ps.find("softShadow")==ps.npos && ps.find("bumpMat")==ps.npos &&
        ps.find("samplerCube")==ps.npos && ps.find("sampler3D")==ps.npos &&
        vs.find("c[58]")!=vs.npos) {
        for (size_t i=0;i<first;) {
            const size_t next=ps.find('\n',i);
            if (next==ps.npos) break;
            std::string line=ps.substr(i,next-i);
            if (line.find("uniform sampler2D texSamp")==0 || line.find("uniform vec4 c_")==0)
                decl+=line+"\n";
            i=next+1;
        }
        std::string body=ps.substr(first,end-first);
        // Avoid tight texture seams and specular texels dominating a whole face.
        for (char k='0';k<='3';k++) {
            const std::string sampler=std::string("texSamp")+k, uv=std::string("pT")+k;
            const std::string read="textureProj("+sampler+", "+uv+".xyw)";
            const auto at=body.find(read);
            if(at!=body.npos) body.replace(at,read.size(),"textureProjLod("+sampler+", "+uv+".xyw, 2.5)");
        }
        result="\n  {\n"+body+"\nrtPaint = clamp(r0.rgb, 0.0, 1.0);\n  }\n";
    }
    vs.insert(last,result);
    vs.insert(main,decl);
    return vs;
}
}

