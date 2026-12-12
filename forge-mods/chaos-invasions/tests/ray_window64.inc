static unsigned qa_ray_lines;
static char qa_ray_line[512];
static void QaRayTestLog(HfMod* m,const char* fmt,...)
{
    (void)m;va_list ap;va_start(ap,fmt);
    int n=vsnprintf(qa_ray_line,sizeof qa_ray_line,fmt,ap);
    va_end(ap);CHECK(n>0 && n<(int)sizeof qa_ray_line);++qa_ray_lines;
}
static void TestQaRay(void)
{
    const HfApi* before=hf;
    HfMod* prior=self;
    HfApi api={0};api.log=QaRayTestLog;hf=&api;self=(HfMod*)&api;
    unsigned c=checks;
    QaRayWindow prior_window=qa_ray_window;memset(&qa_ray_window,0,sizeof qa_ray_window);
    QaRaySample(0,4,6);
    CHECK(!qa_ray_lines);
    for(unsigned i=0;i<8192;++i){
        QaRayObserve(127,0);
        if(i<4096)QaRayObserve(127,1);
    }
    QaRayObserve(7,0);QaRayObserve(64,0);QaRayObserve(128,0);QaRayObserve(0,0);
    QaRaySample(999,4,6);CHECK(!qa_ray_lines);
    QaRaySample(1000,4,6);
    CHECK(qa_ray_lines==1 && strstr(qa_ray_line,"edge=begin enqueue=8192,1,1,1 reject=4096,0,0,0"));
    QaRayObserve(127,1);QaRaySample(2000,4,6);
    CHECK(qa_ray_lines==2 && strstr(qa_ray_line,"edge=active") && strstr(qa_ray_line,"all7f=8192,4097"));
    QaRaySample(3000,4,6);CHECK(qa_ray_lines==3 && strstr(qa_ray_line,"edge=quiet"));
    QaRaySample(4000,4,6);CHECK(qa_ray_lines==3);
    QaRaySample(18000,4,6);CHECK(qa_ray_lines==4 && strstr(qa_ray_line,"span=14000"));
    QaRayObserve(127,0);QaRaySample(18100,5,3);
    CHECK(qa_ray_lines==5 && strstr(qa_ray_line,"epoch=4/5 state=6/3 edge=transition") && strstr(qa_ray_line,"enqueue=1,"));
    QaRaySample(19100,5,3);CHECK(strstr(qa_ray_line,"edge=quiet"));
    qa_ray_window.previous[0]=0xffffffffu;
    InterlockedExchange(&qa_ray_bins[0],1);
    QaRaySample(20100,5,3);CHECK(strstr(qa_ray_line,"enqueue=2,"));
    QaRaySample(21100,5,3);
    CHECK(strstr(qa_ray_line,"edge=quiet"));
    unsigned quiet=qa_ray_lines;
    QaRaySample(201101,5,3);CHECK(qa_ray_lines==quiet);
    for(unsigned i=1;i<=3601;++i){QaRayObserve(127,1);QaRaySample(201101+1000*i,5,3);}
    CHECK(qa_ray_lines==3600 && strstr(qa_ray_line,"stop=1"));
    memset(&qa_ray_window,0,sizeof qa_ray_window);
    for(unsigned i=0;i<8;++i)InterlockedExchange(&qa_ray_bins[i],0);
    qa_ray_window=prior_window;hf=before;self=prior;
    printf("PASS %u R04 bounded ray window assertions\n",checks-c);
}
