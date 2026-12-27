// Exercise HPS downloads, the AP68030 and the upstream true-color test ROM.
#include "Vboot.h"
#include <fstream>
#include <string>
#include <iterator>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace std;

static void run(Vboot &b, int n) {
    for(int i=0;i<n;++i) {
        b.clk=0; b.eval();
        b.clk=1; b.eval();
    }
}

static void word(Vboot &b, unsigned w) {
    b.word=w;
    b.strobe=1; run(b,1);
    b.strobe=0; run(b,5);
    int timeout=100;
    while(b.waiting && timeout--) run(b,1);
    if(b.waiting) throw runtime_error("ioctl_wait timeout");
}

static void finish(Vboot &b) {
    b.fp=0; b.uio=0; run(b,6);
}

static void transfer(Vboot &b,const vector<uint8_t> &rom, unsigned index=0) {
    b.fp=1; word(b,0x55); word(b,index); finish(b);
    b.fp=1; word(b,0x53); word(b,1); finish(b);
    b.fp=1; word(b,0x54);
    for(auto w:rom) word(b,w);
    finish(b);
    b.fp=1; word(b,0x53); word(b,0); finish(b);
}

static void status(Vboot &b,unsigned cfg) {
    b.uio=1; word(b,0x1e); word(b,cfg&0xffff); word(b,cfg>>16);
    for(int i=2;i<8;i++) word(b,0);
    finish(b);
}


static unsigned read_mem(Vboot &b, unsigned addr, unsigned n=4) {
    unsigned v=0;
    for(unsigned i=0;i<n;++i) {
        b.inspect=addr+i; b.eval();
        v=(v<<8)|b.data;
    }
    return v;
}

static void check_bytes(Vboot &b, unsigned base, const vector<uint8_t> &src) {
    for(unsigned i=0;i<src.size();++i)
        if(read_mem(b,base+i,1)!=src[i])
            throw runtime_error("byte mismatch at "+to_string(base+i));
}

static void check_frame(Vboot &b, bool standby) {
    int frames=0,w=0,h=0,px=0,red=0,green=0,blue=0,magenta=0,yellow=0;
    bool lastV=true, lastDE=false;
    for(unsigned i=0;i<2000000;++i) {
        run(b,1);
        if(!b.pixel) continue;
        if(!b.vs && lastV) {
            if(frames++) {
                cout<<"Raster "<<w<<" x "<<h<<", "<<px<<" active pixels"<<endl;
                if(standby) {
                    if(w!=640 || h!=480 || px!=640*480)
                        throw runtime_error("standby timing");
                } else {
                    cout<<"RGB counts "<<red<<" "<<green<<" "<<blue<<" "<<magenta<<" "<<yellow<<endl;
                    // Each of the 240 lines is displayed twice. The 64x64
                    // checkerboard replaces 20 blue and 44 green rows.
                    if(w!=640 || h!=480 || px!=640*480 ||
                       red!=2*(64*240-32) || blue!=2*(576*120-88-64*20) ||
                       green!=2*(576*120-120-64*44+14) ||
                       magenta!=4096 || yellow!=4096)
                        throw runtime_error("Videl frame colors");
                }
                return;
            }
            w=h=px=red=green=blue=magenta=yellow=0;
        }
        lastV=b.vs;
        if(b.de && !lastDE) {
            if(standby && frames && h && w!=640) throw runtime_error("line width");
            w=0; ++h;
        }
        lastDE=b.de;
        if(!b.de) continue;
        if(standby && b.rgb) throw runtime_error("standby not blank");
        ++w; ++px;
        red+=b.rgb==0xff0000; green+=b.rgb==0x00ff00; blue+=b.rgb==0x0000ff;
        magenta+=b.rgb==0xff00ff; yellow+=b.rgb==0xffff00;
    }
    throw runtime_error("missing sync");
}

static void boundaries(Vboot &b, bool small) {
    status(b, (small ? 8:0) | 1);
    // 68030 reset vectors, supervisor mode, copy a cartridge long to
    // the end of RAM, write a byte lane and copy the result to $1000.
    uint8_t high=small?0x3f:0xdf;
    vector<uint8_t> rom={
        0x00,0x01,0,0, 0x00,0xe0,0,8,
        0x46,0xfc,0x27,0x00,
        0x20,0x39,0x00,0xfb,0xff,0xfc,
        0x23,0xc0,0x00,high,0xff,0xfc,
        0x13,0xfc,0x00,0x5a,0x00,high,0xff,0xfd,
        0x20,0x39,0x00,high,0xff,0xfc,
        0x23,0xc0,0,0,0x10,0x00,
        0x60,0xfe
    };
    rom.resize(512*1024);
    for(unsigned i=48;i<rom.size();++i) rom[i]=(i*37)^(i>>8)^(i>>16);
    transfer(b,rom,small?1:0);
    run(b,32);
    check_bytes(b,0xe00000,rom);
    status(b,small?8:0);
    run(b,30000);
    unsigned last=small?0x3ffffc:0xdffffc;
    if(!b.running || b.halted || b.ram_mb!=(small?4:14) ||
       read_mem(b,last)!=0x125a5678 || read_mem(b,0x1000)!=0x125a5678) {
        cerr<<"PC "<<hex<<b.pc<<" RAM end "<<read_mem(b,last)<<" copy "<<read_mem(b,0x1000)
            <<" running "<<int(b.running)<<" halted "<<int(b.halted)<<endl;
        throw runtime_error("RAM boundary");
    }
    cout<<"PASS "<<int(b.ram_mb)<<" MiB, 512 KiB ROM, cartridge and CPU byte lanes"<<endl;
}

// EmuTOS probes the empty SCSI CD drive even with no images mounted.
// Poll GET_SDSTAT every 8192 clocks and return an empty block, as Main
// does without a Falcon backend. This selects the core's built-in INQUIRY.
// Drive the bus one clock at a time to keep sampling video throughout.
struct EmptyMedia {
    unsigned cycle=0, cmd=0, lba=0;

    void drive(Vboot &b) {
        unsigned t=cycle++%8192;
        if(t==0) { b.uio=1; b.word=0x16; b.strobe=1; }
        if(t%6==1) b.strobe=0;
        if(t==1) cmd=b.reply;
        if(t==6 || t==12 || t==18) { b.word=0; b.strobe=1; }
        if(t==13) lba=b.reply;
        if(t==19) lba|=unsigned(b.reply)<<16;
        if(t==24) b.uio=0;
        if(!(cmd&3)) return;

        if(t==30) {
            // Single 512-byte read, slot 6, SCSI response window.
            if(cmd!=0x8099 || lba>>24!=0x7e) throw runtime_error("unexpected disk access");
            b.uio=1; b.word=0x617; b.strobe=1;
        }
        constexpr unsigned end=36+512*6;
        if(t>=36 && t<end && t%6==0) { b.word=0; b.strobe=1; }
        if(t==end) { b.uio=0; cmd=0; }
    }
};

// Optional cold boot with a user-supplied 512 KiB EmuTOS 1.4 image.
// Send one complete frame to stdout so no ROM or screenshot is committed.
static void capture(Vboot &b, const char *path, unsigned frames) {
    if(frames<12 || frames>3600) throw runtime_error("expected 12 to 3600 frames");
    ifstream f(path,ios::binary|ios::ate);
    if(f.tellg()!=524288) throw runtime_error("expected 512 KiB EmuTOS image");
    f.seekg(0);
    vector<uint8_t> rom(524288);
    if(!f.read(reinterpret_cast<char*>(rom.data()),rom.size()))
        throw runtime_error("cannot read EmuTOS");
    status(b,8);
    transfer(b,rom);
    run(b,200);
    check_bytes(b,0xe00000,rom);
    if(!b.running || b.ram_mb!=4) throw runtime_error("ROM load or RAM size");

    bool lastV=true, lastDE=false;
    EmptyMedia media;
    vector<uint8_t> pixels;
    unsigned w=0,h=0;
    for(unsigned frame=0;frame<=frames;++frame) {
        pixels.clear();
        w=h=0;
        for(unsigned i=0;;++i) {
            if(i==1000000) throw runtime_error("VGA sync timeout");
            media.drive(b);
            run(b,1);
            if(b.halted) throw runtime_error("68030 halted");
            if(!b.pixel) continue;
            bool sync=lastV && !b.vs;
            lastV=b.vs;
            if(sync) break;
            if(b.de && !lastDE) { w=0; ++h; }
            lastDE=b.de;
            if(!b.de || frame!=frames) continue;
            ++w;
            pixels.push_back(b.rgb>>16);
            pixels.push_back(b.rgb>>8);
            pixels.push_back(b.rgb);
        }
    }
    // EmuTOS low-memory variables phystop, _v_bas_ad and _hz_200.
    unsigned screen=read_mem(b,0x44e), ticks=read_mem(b,0x4ba);
    if(read_mem(b,0x42e)!=0x400000 || !screen || screen>=0x400000 || ticks<frames ||
       w!=640 || h!=480 || pixels.size()!=w*h*3)
        throw runtime_error("EmuTOS memory, timer or VGA geometry");
    cerr<<"EmuTOS frame "<<frames<<" ticks "<<ticks<<" video base 0x"<<hex<<screen<<endl;
    cout<<"P6\n640 480\n255\n";
    cout.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());
    if(!cout) throw runtime_error("frame output");
}

int main(int argc, char **argv) {
    Vboot b;
    b.reset=1; run(b,500);
    b.reset=0; run(b,100);
    if(b.running) throw runtime_error("ran without TOS");
    if(argc==3) {
        auto frames=stoul(argv[2]);
        if(frames>3600) throw runtime_error("too many frames");
        capture(b,argv[1],frames);
        b.final();
        return 0;
    }
    if(argc!=1) throw runtime_error("usage: Vboot [etos512us.img frames]");
    check_frame(b,true);
    vector<uint8_t> cart(128*1024);
    for(unsigned i=0;i<cart.size();++i) cart[i]=(i*13)^(i>>10);
    cart[cart.size()-4]=0x12; cart[cart.size()-3]=0x34;
    cart[cart.size()-2]=0x56; cart[cart.size()-1]=0x78;
    cart.push_back(0x99);
    transfer(b,cart,2);
    cart.pop_back();
    check_bytes(b,0xfa0000,cart);
    if(b.running) throw runtime_error("cartridge released reset");
    cout<<"PASS standby video, cartridge range and reset"<<endl;
    vector<uint8_t> oversized(512*1024+1,0x55);
    oversized.back()=0xaa;
    transfer(b,oversized);
    run(b,100);
    if(b.running || read_mem(b,0xe00000,1)!=0x55)
        throw runtime_error("oversized TOS");
    cout<<"PASS oversized TOS rejected without wraparound"<<endl;
    boundaries(b,false);
    boundaries(b,true);
    ifstream f("tb/system/rom/tc640_test.bin", ios::binary);
    vector<uint8_t> rom((istreambuf_iterator<char>(f)),istreambuf_iterator<char>());
    if(rom.size()!=410) throw runtime_error("missing tc640_test.bin");
    rom.resize(512*1024);
    status(b,1);
    transfer(b,rom,1);
    status(b,0);
    unsigned last=0x100000+163*1536+363*2;
    for(unsigned i=0;i<2000 && read_mem(b,last,2)!=0xf81f;++i) run(b,10000);
    run(b,10000);
    cout<<"PC "<<hex<<b.pc<<dec<<" reads "<<b.reads<<" writes "<<b.writes<<" bursts "<<b.bursts<<endl;
    if(b.halted || !b.bursts) throw runtime_error("CPU halted or no bursts");
    for(unsigned y=0;y<240;++y) for(unsigned x=0;x<768;++x) {
        unsigned expected=(x==y*2 || x>=640)?0xffff:(x<64?0xf800:(y<120?0x001f:0x07e0));
        if(y>=100 && y<164 && x>=300 && x<364)
            expected=(((x-300)^(y-100))&8)?0xffe0:0xf81f;
        if(read_mem(b,0x100000+y*1536+x*2,2)!=expected)
            throw runtime_error("framebuffer mismatch at "+to_string(x)+","+to_string(y));
    }
    cout<<"PASS CPU and blitter framebuffer, all 184320 words"<<endl;
    run(b,600000);
    check_frame(b,false);
    cout<<"PASS Falcon030 video fetch and true color scanout"<<endl;
    b.final();
}
