#ifndef CLICKER_USER_SETTINGS_H
#define CLICKER_USER_SETTINGS_H

/* Per-user state keeps the application directory independent of writable files. */
#define USER_SETTINGS_KEY L"Software\\MouseClicker\\Restart"
#define USER_RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define USER_RUN_NAME L"NativeMouseClicker.Restart"

static LONG user_settings_read(char *data,DWORD capacity,DWORD *length) {
    HKEY key;LONG error=RegOpenKeyExW(HKEY_CURRENT_USER,USER_SETTINGS_KEY,0,KEY_QUERY_VALUE,&key);
    if(error!=ERROR_SUCCESS)return error;
    DWORD type=0,size=capacity-1;error=RegQueryValueExW(key,L"Settings",0,&type,(BYTE*)data,&size);RegCloseKey(key);
    if(error!=ERROR_SUCCESS)return error;
    if(type!=REG_BINARY||!size||size>=capacity)return ERROR_INVALID_DATA;
    data[size]=0;*length=size;return ERROR_SUCCESS;
}
static LONG user_settings_write(const char *data,DWORD length) {
    HKEY key;LONG error=RegCreateKeyExW(HKEY_CURRENT_USER,USER_SETTINGS_KEY,0,0,0,KEY_SET_VALUE,0,&key,0);
    if(error!=ERROR_SUCCESS)return error;
    error=RegSetValueExW(key,L"Settings",0,REG_BINARY,(const BYTE*)data,length);RegCloseKey(key);return error;
}
static LONG user_startup_command(WCHAR *command,UINT capacity) {
    WCHAR executable[MAX_PATH];DWORD n=GetModuleFileNameW(0,executable,MAX_PATH);
    static const WCHAR suffix[]=L"\" --autostart";
    UINT tail=(UINT)(sizeof(suffix)/sizeof(WCHAR));
    if(!n||n>=MAX_PATH)return ERROR_FILENAME_EXCED_RANGE;
    if(n+tail+1>capacity||n+tail>=260)return ERROR_FILENAME_EXCED_RANGE;
    command[0]=L'"';for(DWORD i=0;i<n;i++)command[i+1]=executable[i];
    for(UINT i=0;i<tail;i++)command[n+1+i]=suffix[i];
    return ERROR_SUCCESS;
}
static LONG user_startup_read(BOOL *enabled,BOOL *current) {
    HKEY key;*enabled=FALSE;*current=FALSE;
    LONG error=RegOpenKeyExW(HKEY_CURRENT_USER,USER_RUN_KEY,0,KEY_QUERY_VALUE,&key);
    if(error==ERROR_FILE_NOT_FOUND)return ERROR_SUCCESS;
    if(error!=ERROR_SUCCESS)return error;
    WCHAR stored[512],expected[512];DWORD type=0,size=sizeof(stored)-sizeof(WCHAR);
    error=RegQueryValueExW(key,USER_RUN_NAME,0,&type,(BYTE*)stored,&size);RegCloseKey(key);
    if(error==ERROR_FILE_NOT_FOUND)return ERROR_SUCCESS;
    if(error!=ERROR_SUCCESS)return error;
    if(type!=REG_SZ||size%sizeof(WCHAR))return ERROR_INVALID_DATA;
    stored[size/sizeof(WCHAR)]=0;*enabled=stored[0]!=0;
    if(user_startup_command(expected,512)==ERROR_SUCCESS)*current=lstrcmpW(stored,expected)==0;
    return ERROR_SUCCESS;
}
static LONG user_startup_set(BOOL enabled) {
    HKEY key;WCHAR command[512];LONG error;
    if(enabled){error=user_startup_command(command,512);if(error!=ERROR_SUCCESS)return error;
        error=RegCreateKeyExW(HKEY_CURRENT_USER,USER_RUN_KEY,0,0,0,KEY_SET_VALUE,0,&key,0);
    }else error=RegOpenKeyExW(HKEY_CURRENT_USER,USER_RUN_KEY,0,KEY_SET_VALUE,&key);
    if(!enabled&&error==ERROR_FILE_NOT_FOUND)return ERROR_SUCCESS;
    if(error!=ERROR_SUCCESS)return error;
    if(enabled){UINT n=0;while(command[n])n++;error=RegSetValueExW(key,USER_RUN_NAME,0,REG_SZ,(const BYTE*)command,(n+1)*sizeof(WCHAR));}
    else error=RegDeleteValueW(key,USER_RUN_NAME);
    RegCloseKey(key);return error==ERROR_FILE_NOT_FOUND?ERROR_SUCCESS:error;
}
static BOOL user_diagnostic_path(WCHAR *path,UINT capacity) {
    DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",path,capacity);
    static const WCHAR directory[]=L"\\MouseClicker",suffix[]=L"\\MouseClicker.diagnostic.log";
    if(!n||n>=capacity||n+(sizeof(directory)+sizeof(suffix))/sizeof(WCHAR)>=capacity)return FALSE;
    for(UINT i=0;i<sizeof(directory)/sizeof(WCHAR);i++)path[n+i]=directory[i];
    if(!CreateDirectoryW(path,0)&&GetLastError()!=ERROR_ALREADY_EXISTS)return FALSE;
    n+=(UINT)(sizeof(directory)/sizeof(WCHAR))-1;
    for(UINT i=0;i<sizeof(suffix)/sizeof(WCHAR);i++)path[n+i]=suffix[i];
    return TRUE;
}
#endif
