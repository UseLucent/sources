/* No-op stub for Windows Media Foundation (mfplat.dll) so OpenCV's cv2.pyd
   loads on Windows N / debloated images that lack Media Foundation. Clarity
   never uses cv2 video I/O (MSMF), so these are never actually called. */
#define STUB(name) __declspec(dllexport) long long name(void){ return 0x80004001LL; }
STUB(MFStartup)
STUB(MFCreateMediaType)
STUB(MFFrameRateToAverageTimePerFrame)
STUB(MFCreateMFByteStreamOnStream)
STUB(MFCreateAttributes)
STUB(MFCreateSample)
STUB(MFCreateMemoryBuffer)
