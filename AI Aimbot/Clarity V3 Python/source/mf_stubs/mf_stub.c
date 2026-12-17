#define STUB(name) __declspec(dllexport) long long name(void){ return 0x80004001LL; }
STUB(MFCreateDeviceSource)
STUB(MFEnumDeviceSources)
