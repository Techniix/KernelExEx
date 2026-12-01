/* d3dtest: Direct3D 9 smoke test for tests/display/vesatest.py (D3DTEST=1).
   Creates a 320x240 window, a HAL device, clears it to pure red, draws a green
   triangle with a vertex buffer, presents, and writes what happened to C:\D3D9.TXT.
   Leaves the window up for 60 s so the test can take a screenshot. */
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>

static FILE *out;
#define LOG(...) (fprintf(out, __VA_ARGS__), fflush(out))

struct V { float x, y, z, rhw; DWORD c; };

static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcA(h, m, w, l); }

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
	WNDCLASSA wc = { 0 };
	HWND hw;
	IDirect3D9 *d3d;
	IDirect3DDevice9 *dev = NULL;
	IDirect3DVertexBuffer9 *vb = NULL;
	D3DPRESENT_PARAMETERS pp = { 0 };
	D3DADAPTER_IDENTIFIER9 id;
	HRESULT hr;
	void *p;
	struct V tri[3] = { { 160, 40, 0.5f, 1, 0xff00ff00 }, { 280, 200, 0.5f, 1, 0xff00ff00 }, { 40, 200, 0.5f, 1, 0xff00ff00 } };
	DWORD t;
	out = fopen("C:\\D3D9.TXT", "w");
	if (!out)
		return 1;
	wc.lpfnWndProc = wp;
	wc.hInstance = inst;
	wc.lpszClassName = "kexd3d";
	RegisterClassA(&wc);
	hw = CreateWindowExA(WS_EX_TOPMOST, "kexd3d", "kexd3d", WS_POPUP | WS_VISIBLE, 0, 0, 320, 240, NULL, NULL, inst, NULL);
	{
		/* which file "d3d9.dll" became (KnownDLLs), and what a full path loads */
		char f[MAX_PATH], sys[MAX_PATH];
		HMODULE m;
		/* imported as d3d9.dll; KnownDLLs makes it kexd3d9.dll */
		LOG("kexd3d9.dll %s\n", GetModuleHandleA("kexd3d9.dll") ? "loaded" : "not loaded");
		GetSystemDirectoryA(sys, sizeof(sys));
		lstrcatA(sys, "\\D3D9.DLL");
		m = LoadLibraryA(sys);
		GetModuleFileNameA(m, f, sizeof(f));
		LOG("full path: %s%s\n", f, m && GetProcAddress(m, "KexDecoy") ? " (decoy)" : "");
	}
	d3d = Direct3DCreate9(D3D_SDK_VERSION);
	LOG("Direct3DCreate9: %p\n", (void *) d3d);
	if (!d3d)
		return 2;
	if (SUCCEEDED(IDirect3D9_GetAdapterIdentifier(d3d, 0, 0, &id)))
		LOG("adapter: %s / %s\n", id.Description, id.Driver);
	pp.Windowed = TRUE;
	pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
	pp.BackBufferFormat = D3DFMT_UNKNOWN;
	pp.hDeviceWindow = hw;
	hr = IDirect3D9_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, hw, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev);
	LOG("CreateDevice: %08lx\n", (unsigned long) hr);
	if (FAILED(hr))
		return 3;
	hr = IDirect3DDevice9_CreateVertexBuffer(dev, sizeof(tri), 0, D3DFVF_XYZRHW | D3DFVF_DIFFUSE, D3DPOOL_MANAGED, &vb, NULL);
	LOG("CreateVertexBuffer: %08lx\n", (unsigned long) hr);
	if (SUCCEEDED(hr) && SUCCEEDED(IDirect3DVertexBuffer9_Lock(vb, 0, 0, &p, 0)))
	{
		memcpy(p, tri, sizeof(tri));
		IDirect3DVertexBuffer9_Unlock(vb);
	}
	for (t = GetTickCount(); GetTickCount() - t < 60000;)
	{
		MSG m;
		while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE))
			DispatchMessageA(&m);
		IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xffff0000, 1.0f, 0);
		if (SUCCEEDED(IDirect3DDevice9_BeginScene(dev)))
		{
			if (vb)
			{
				IDirect3DDevice9_SetStreamSource(dev, 0, vb, 0, sizeof(struct V));
				IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
				IDirect3DDevice9_DrawPrimitive(dev, D3DPT_TRIANGLELIST, 0, 1);
			}
			IDirect3DDevice9_EndScene(dev);
		}
		hr = IDirect3DDevice9_Present(dev, NULL, NULL, NULL, NULL);
		if (GetTickCount() - t > 2000)   /* 2 s of frames: report, then keep drawing */
		{
			IDirect3DSurface9 *rt, *sys;
			D3DLOCKED_RECT lr;
			LOG("Present: %08lx\nframes ok\n", (unsigned long) hr);
			/* what was drawn, read back: corner red, triangle centre green */
			if (SUCCEEDED(IDirect3DDevice9_GetRenderTarget(dev, 0, &rt)))
			{
				D3DSURFACE_DESC d;
				IDirect3DSurface9_GetDesc(rt, &d);
				if (SUCCEEDED(IDirect3DDevice9_CreateOffscreenPlainSurface(dev, d.Width, d.Height, d.Format, D3DPOOL_SYSTEMMEM, &sys, NULL)))
				{
					if (SUCCEEDED(IDirect3DDevice9_GetRenderTargetData(dev, rt, sys))
						&& SUCCEEDED(IDirect3DSurface9_LockRect(sys, &lr, NULL, D3DLOCK_READONLY)))
					{
						int bpp = d.Format == D3DFMT_R5G6B5 || d.Format == D3DFMT_X1R5G5B5 ? 2 : 4;
						unsigned char *b = lr.pBits;
						unsigned long c = 0, m = 0;
						memcpy(&c, b + 10 * lr.Pitch + 10 * bpp, bpp);
						memcpy(&m, b + 150 * lr.Pitch + 160 * bpp, bpp);
						LOG("format %d: pixel (10,10) %08lx, (160,150) %08lx\n", (int) d.Format, c, m);
						IDirect3DSurface9_UnlockRect(sys);
					}
					IDirect3DSurface9_Release(sys);
				}
				IDirect3DSurface9_Release(rt);
			}
			break;
		}
		Sleep(30);
	}
	for (t = GetTickCount(); GetTickCount() - t < 60000;)
	{
		MSG m;
		while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE))
			DispatchMessageA(&m);
		IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xffff0000, 1.0f, 0);
		if (SUCCEEDED(IDirect3DDevice9_BeginScene(dev)))
		{
			if (vb)
				IDirect3DDevice9_DrawPrimitive(dev, D3DPT_TRIANGLELIST, 0, 1);
			IDirect3DDevice9_EndScene(dev);
		}
		IDirect3DDevice9_Present(dev, NULL, NULL, NULL, NULL);
		Sleep(50);
	}
	fclose(out);
	return 0;
}
