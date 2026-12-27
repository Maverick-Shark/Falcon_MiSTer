// Exercise the template scaler before ROM load and with 640 x 480 and 800 x 600 input.
// Times are in picoseconds. Only rising edges are used by the VHDL.
#include "Vascal.h"
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
using namespace std;

static constexpr unsigned base=0x1e800000, slotSize=0x200000, burst=256;

struct Bench {
    Vascal s;
    uint64_t video=0, hdmi=0, ram=0;
    unsigned edges=0, pixels=0, lines=0, frames=0;
    unsigned pending=0, cycles=0, writes=0, reads=0, peak=0;
    bool lastV=false,lastH=false;

    Bench() {
        s.o_ce=0; s.run=s.iauto=1;
        s.mode=8;
        s.format=1;
        s.htotal=2200; s.hsstart=2008; s.hsend=2052; s.hdisp=1920; s.hmax=1919;
        s.vtotal=1125; s.vsstart=1084; s.vsend=1089; s.vdisp=1080; s.vmax=1079;
        s.i_r=s.i_g=s.i_b=0x55;
        s.reset_na=0;
        for(int i=0;i<32;++i) step();
        s.reset_na=1;
        // Main enables scaler output with the first configuration command.
        for(int i=0;i<32;++i) step();
        s.o_ce=1;
    }

    void monitor() {
        if(!lastV && s.o_vs) {
            if(frames && (lines!=1125 || edges!=2200*1125 || pixels!=1920*1080))
                throw runtime_error("output timing");
            frames++;
            pixels=lines=edges=0;
        }
        if(!lastH && s.o_hs) ++lines;
        pixels+=s.o_de;
        lastV=s.o_vs; lastH=s.o_hs;
        ++edges;
        if(edges>2200*1126) throw runtime_error("missing output sync");
    }

    void bridge() {
        s.avl_waitrequest=(++cycles%37)==0;
        s.avl_readdatavalid=pending!=0;
        if(pending) --pending;
        if(s.avl_waitrequest || !(s.avl_read || s.avl_write)) return;
        if(s.avl_burstcount!=16 || s.avl_read==s.avl_write)
            throw runtime_error("invalid Avalon burst");
        uint64_t a=uint64_t(s.avl_address)*16;
        if(a<base || a+burst>base+3*slotSize) {
            cerr<<"address 0x"<<hex<<a<<dec<<" at "<<cycles<<" bridge clocks"<<endl;
            throw runtime_error("outside scaler slots");
        }
        unsigned offset=(a-base)%slotSize;
        if(s.avl_write) {
            peak=max(peak,offset+burst);
            ++writes;
        } else {
            pending+=16;
            ++reads;
        }
    }

    bool step() {
        uint64_t now=min({video,hdmi,ram});
        bool inputEdge=video==now, outputEdge=hdmi==now, busEdge=ram==now;
        if(busEdge) { bridge(); ram+=10000; }
        if(inputEdge) video+=31250;
        if(outputEdge) hdmi+=6734;
        s.i_clk=inputEdge; s.o_clk=outputEdge; s.avl_clk=busEdge;
        s.eval();
        if(outputEdge && s.o_ce) monitor();
        s.i_clk=s.o_clk=s.avl_clk=0;
        s.eval();
        return inputEdge;
    }

    void frame(unsigned w,unsigned h) {
        // 640x480 at 25 MHz or 800x600 at 32 MHz. The sync inputs
        // are active high after the shell's polarity normalization.
        const bool vga=w==640;
        unsigned phase=0;
        for(unsigned y=0;y<(vga?525:625);++y) {
            for(unsigned x=0;x<(vga?800:1024);) {
                s.i_de=x<w && y<h;
                s.i_hs=vga?(x>=656 && x<752):(x>=840 && x<968);
                s.i_vs=vga?(y>=490 && y<492):(y>=601 && y<605);
                phase+=vga?25:32;
                s.i_ce=phase>=32;
                if(s.i_ce) {++x; phase-=32;}
                while(!step()) {}
            }
        }
        cout<<"source "<<s.i_hdmax+1<<"x"<<s.i_vdmax+1
            <<" writes "<<writes<<" reads "<<reads<<" peak "<<peak<<endl;
    }
};

int main(int argc,char **argv) {
    Verilated::commandArgs(argc,argv);
    Bench b;
    while(b.frames<2) b.step();
    cout<<"PASS 1920x1080 timing before first video input"<<endl;
    for(unsigned w : {640,800}) {
        unsigned h=w*3/4;
        unsigned frames=b.frames, reads=b.reads;
        for(int i=0;i<5;i++) b.frame(w,h);
        if(b.s.i_hdmax+1!=w || b.s.i_vdmax+1!=h ||
           b.peak<w*h*3 || b.reads==reads || b.frames-frames<4)
            throw runtime_error("scaler geometry or missing frame");
        cout<<"PASS "<<w<<"x"<<h<<" capture, 1080p output and DDR isolation"<<endl;
    }
    b.s.final();
}
