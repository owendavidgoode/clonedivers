#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include "../src/vpm_compat.c"
static unsigned checks;
#undef assert
#define assert(x) do { ++checks; if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);ExitProcess(1);} } while(0)
int main(int argc,char** argv)
{
    assert(argc==2);
    HANDLE file=CreateFileA(argv[1],GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    assert(file!=INVALID_HANDLE_VALUE);
    assert(!VerifyFile(file));
    HANDLE writer=CreateFileA(argv[1],GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
    assert(writer==INVALID_HANDLE_VALUE);
    assert(GetLastError()==ERROR_SHARING_VIOLATION);
    CloseHandle(file);
    char folder[MAX_PATH],path[MAX_PATH];
    assert(GetTempPathA(MAX_PATH,folder));assert(GetTempFileNameA(folder,"vpc",0,path));
    file=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    assert(file!=INVALID_HANDLE_VALUE && VerifyFile(file));
    CloseHandle(file);assert(DeleteFileA(path));
    puts("upstream hash accepted; changed file refused; write sharing denied during qualification");
    printf("hash_file_test: %u checks, 0 failed\n",checks);
    return 0;
}
