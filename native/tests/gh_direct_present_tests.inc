// Real WGL target; tiny authored 2x2 color fixture, not a captured game frame.
#include "../runtime/direct_present_bridge.hpp"
static std::array<uint32_t,64> g_direct_test_pixels;
static void DirectReadTest(unsigned w,unsigned h) {
    Check(w==8 && h==8);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,0);glReadBuffer(GL_BACK);glBindBuffer(GL_PIXEL_PACK_BUFFER,0);glPixelStorei(GL_PACK_ROW_LENGTH,0);
    glReadPixels(0,0,w,h,GL_BGRA,GL_UNSIGNED_BYTE,g_direct_test_pixels.data());
}
static void VerifyDirectWindow() {
    const RECT p=direct::Picture(8,8,false), odd=direct::Picture(9,7,true);
    Check(p.left==0 && p.right==8 && p.top==1 && p.bottom==7);
    Check(odd.left==0 && odd.right==9 && odd.top==1 && odd.bottom==6);
    Check(direct::Picture(0,8,true).right==0);
    HGLRC old=wglGetCurrentContext();HDC old_dc=wglGetCurrentDC();
    WNDCLASSW c{};c.style=CS_OWNDC;c.lpfnWndProc=DefWindowProcW;c.hInstance=GetModuleHandleW(nullptr);
    c.lpszClassName=L"GhouliesWglAuthoredFixture";
    Check(RegisterClassW(&c)!=0);
    HWND w=CreateWindowExW(0,c.lpszClassName,L"",WS_POPUP,0,0,8,8,nullptr,nullptr,c.hInstance,nullptr);
    Check(w!=nullptr); // never shown
    direct::wide=false;
    direct::child.store(w);
    GLuint tex=0;glGenTextures(1,&tex);glBindTexture(GL_TEXTURE_2D,tex);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
    const uint32_t data[]{0xffff0000,0xff00ff00,0xff0000ff,0xffffffff};
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,2,2,0,GL_BGRA,GL_UNSIGNED_BYTE,data);
    glFlush(); 
    GLsync ready=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);Check(ready!=nullptr);
    const auto status=glClientWaitSync(ready,GL_SYNC_FLUSH_COMMANDS_BIT,1000000000ull);glDeleteSync(ready);
    Check(status==GL_ALREADY_SIGNALED || status==GL_CONDITION_SATISFIED);
    GhDirectWindow win;
    g_direct_before_swap=DirectReadTest;
    Check(win.Show(tex,2,2,pace::Transfer{7},true));
    const auto rgb=[](unsigned x,unsigned y){return g_direct_test_pixels[y*8+x]&0xffffff;};
    Check(rgb(0,0)==0 && rgb(3,7)==0 && rgb(0,6)==0xff0000 && rgb(7,6)==0x00ff00 &&
          rgb(0,1)==0x0000ff && rgb(7,1)==0xffffff);
    direct::Publish(7,true);
    direct::Publish(6,false);Check(direct::Active()); // an older legacy frame can't displace newer WGL
    Check(win.Show(0,0,0,{},false) && rgb(0,6)==0xff0000);
    direct::Publish(8,false);Check(!direct::Active());
    Check(!!wglMakeCurrent(old_dc,old));glDeleteTextures(1,&tex);
    g_direct_before_swap=nullptr;direct::child.store(nullptr);direct::newest.store(0);
    DestroyWindow(w);
    UnregisterClassW(c.lpszClassName,c.hInstance);
    std::puts("PASS direct WGL: synthetic RGB/orientation, letterbox, retained repaint and fallback order");
}
