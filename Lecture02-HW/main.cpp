#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#pragma comment(linker, "/entry:WinMainCRTStartup /subsystem:console")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

ID3D11Device* g_pd3dDevice = nullptr;          // 리소스 생성자 (공장), stream
ID3D11DeviceContext* g_pImmediateContext = nullptr;   // 커맨드 리스트를 가지고있음, 그리기 명령 수행 (일꾼)
IDXGISwapChain* g_pSwapChain = nullptr;          // 화면 전환 (더블 버퍼링)
ID3D11RenderTargetView* g_pRenderTargetView = nullptr;   // 그림을 그릴 도화지(View), 백버퍼에 접근할 때 쓰임

// GPU 버퍼 및 셰이더
ID3D11Buffer* pVBuffer = nullptr;
ID3D11VertexShader* vShader = nullptr;
ID3D11PixelShader* pShader = nullptr;
ID3D11InputLayout* pInputLayout = nullptr;

// 별의 중심 위치(posX, posY) 변수 선언하기
float g_posX = 0.0f;
float g_posY = 0.0f;
const float g_speed = 0.0001f;
int g_keyFlags[256] = { 0 };

struct Vertex {
    float x, y, z;
    float r, g, b, a;
};

// HLSL (High-Level Shading Language) 소스
const char* shaderSource = R"(
struct VS_INPUT { float3 pos : POSITION; float4 col : COLOR; };
struct PS_INPUT { float4 pos : SV_POSITION; float4 col : COLOR; };

PS_INPUT VS(VS_INPUT input) {
    PS_INPUT output;
    output.pos = float4(input.pos, 1.0f); // 3D 좌표를 4D로 확장
    output.col = input.col;
    return output;
}

float4 PS(PS_INPUT input) : SV_Target {
    return input.col; // 정점에서 계산된 색상을 픽셀에 그대로 적용
}
)";

    // 4. 정점 버퍼 생성 (삼각형 데이터)
    Vertex vertices[] = {
        {  0.0f,  0.5f, 0.5f, 1.0f, 0.0f, 0.5f, 1.0f },
        {  0.5f, -0.2f, 0.5f, 0.8f, 0.1f, 0.6f, 1.0f },
        { -0.5f, -0.2f, 0.5f, 0.8f, 0.1f, 0.6f, 1.0f },

        {  0.0f, -0.5f, 0.5f, 0.0f, 0.9f, 0.9f, 1.0f },
        { -0.5f,  0.2f, 0.5f, 0.1f, 0.7f, 0.85f, 1.0f },
        {  0.5f,  0.2f, 0.5f, 0.1f, 0.7f, 0.85f, 1.0f },
    };

    // --- [5. 정석 게임 루프] ---
    // processInput - OS로부터 쌓인 메세지를 모두 처리함
    void ProcessInput() {
    MSG msg = { 0 };
        // (1) 입력 단계: PeekMessage는 메시지가 없어도 바로 리턴함 (Non-blocking)
        // while을 사용하여 큐에 쌓인 모든 메시지(키보드, 마우스 등)를 한 번에 처리함
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }

void Update() {
        // (2) 업데이트 단계: 여기서 캐릭터의 위치나 로직을 계산함
        // (과제: GetAsyncKeyState 등을 써서 posX, posY를 변경하셈) / 방향키 누르면 여기서 위치 값이 변해야함
        if (GetAsyncKeyState(VK_LEFT))  g_posX -= g_speed;
        if (GetAsyncKeyState(VK_RIGHT)) g_posX += g_speed;
        if (GetAsyncKeyState(VK_UP))    g_posY += g_speed;
        if (GetAsyncKeyState(VK_DOWN))  g_posY -= g_speed;

        // GPU안의 메모리에 접근해서 직접 좌표 수정
        D3D11_MAPPED_SUBRESOURCE mapped;
        if (SUCCEEDED(g_pImmediateContext->Map(pVBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            Vertex* v = (Vertex*)mapped.pData;
            for (int i = 0; i < 6; i++) {
                v[i] = vertices[i];
                v[i].x += g_posX;
                v[i].y += g_posY;
            }
            g_pImmediateContext->Unmap(pVBuffer, 0);
        }
    }

// (3) 출력 단계: 변한 데이터를 바탕으로 화면에 그림
// Render 단계에서 해당위치에 별이 그려지도록
void Render() {
        float clearColor[] = { 0.1f, 0.1f, 0.3f, 1.0f };
        g_pImmediateContext->ClearRenderTargetView(g_pRenderTargetView, clearColor);

        // 렌더링 파이프라인 상태 설정
        g_pImmediateContext->OMSetRenderTargets(1, &g_pRenderTargetView, nullptr);
        D3D11_VIEWPORT vp = { 0, 0, 800, 600, 0.0f, 1.0f };
        g_pImmediateContext->RSSetViewports(1, &vp);

        g_pImmediateContext->IASetInputLayout(pInputLayout);
        UINT stride = sizeof(Vertex), offset = 0;
        g_pImmediateContext->IASetVertexBuffers(0, 1, &pVBuffer, &stride, &offset);

        // Primitive Topology 설정: 삼각형 리스트로 연결하라!
        g_pImmediateContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pImmediateContext->VSSetShader(vShader, nullptr, 0);
        g_pImmediateContext->PSSetShader(pShader, nullptr, 0);

        // 최종 그리기
        // render 단계에서 해당 위치에 별이 그려지도록 구현하기
        // context는 명령, draw로 받고 그리게됨, 6은 정점 갯수(몇개의 버택스를 그릴건지)
        g_pImmediateContext->Draw(6, 0);
        // 화면 교체 (프론트 버퍼와 백 버퍼 스왑)
        g_pSwapChain->Present(0, 0);
}

    LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_DESTROY) { PostQuitMessage(0); return 0; }
        return DefWindowProc(hWnd, message, wParam, lParam);
    }

    int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow) {
        // 1. Window 초기화
        WNDCLASSEXW wcex = { sizeof(WNDCLASSEX) };
        wcex.lpfnWndProc = WndProc;
        wcex.hInstance = hInst;
        wcex.lpszClassName = L"DX11Star";
        RegisterClassExW(&wcex);
        HWND hWnd = CreateWindowW(L"DX11Star", L"과제: GameLoop 육망성", WS_OVERLAPPEDWINDOW, 100, 100, 800, 600, nullptr, nullptr, hInst, nullptr);
        ShowWindow(hWnd, nShow);

        // 2. DX11 초기화 (Device, SwapChain)
        DXGI_SWAP_CHAIN_DESC sd = {};
        sd.BufferCount = 1; 
        sd.BufferDesc.Width = 800; 
        sd.BufferDesc.Height = 600;
        sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; 
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.OutputWindow = hWnd; 
        sd.SampleDesc.Count = 1; 
        sd.Windowed = TRUE;

        // GPU와 통신할 통로(Device)와 화면(SwapChain)을 생성함.
        D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
            D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, nullptr, &g_pImmediateContext);

        // 3. RenderTargetView 렌더 타겟 설정 (도화지 준비)
        ID3D11Texture2D* pBackBuffer = nullptr;
        g_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&pBackBuffer); // 결과가 실패하면 오류메세지 경고 나옴
        if (pBackBuffer != nullptr) { //경고 메세지를 줄이기 위해 if문 제어(예외처리)
            g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_pRenderTargetView);
            pBackBuffer->Release(); // 뷰를 생성했으므로 원본 텍스트는 바로 해제 (중요!)
        }
        else {
            return 0;
        }

        // 4. 셰이더 컴파일 및 생성
        ID3DBlob* vsBlob, * psBlob;
        D3DCompile(shaderSource, strlen(shaderSource), nullptr, nullptr, nullptr, "VS", "vs_4_0", 0, 0, &vsBlob, nullptr);
        D3DCompile(shaderSource, strlen(shaderSource), nullptr, nullptr, nullptr, "PS", "ps_4_0", 0, 0, &psBlob, nullptr);
        g_pd3dDevice->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vShader);
        g_pd3dDevice->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &pShader);

        // 정점의 데이터 형식을 정의(IA 단계에 알려줌) 
        D3D11_INPUT_ELEMENT_DESC layout[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        g_pd3dDevice->CreateInputLayout(layout, 2, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &pInputLayout);
        vsBlob->Release(); psBlob->Release(); // 컴파일용 임시 메모리 해제

        // 5. 정점 버퍼 (Dynamic 설정: 실시간 수정용)
        D3D11_BUFFER_DESC bd = {};
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.ByteWidth = sizeof(vertices);
        bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_pd3dDevice->CreateBuffer(&bd, nullptr, &pVBuffer);

        // --- [정석 게임 루프 실행] ---
        while (true) {
            ProcessInput();

            // 종료 조건 (WndProc에서 PostQuitMessage 호출 시 탈출)
            MSG quitCheck;
            if (PeekMessage(&quitCheck, nullptr, WM_QUIT, WM_QUIT, PM_NOREMOVE)) break;

            Update();
            Render();
        }
    // --- [6. 자원 해제 (Release)] ---
    // 생성(Create)한 모든 객체는 프로그램 종료 전 반드시 Release 해야 함. (중요함)
    // 생성의 역순으로 해제하는 것이 관례임.
        if (pVBuffer) pVBuffer->Release();
        if (pInputLayout) pInputLayout->Release();
        if (vShader) vShader->Release();
        if (pShader) pShader->Release();
        if (g_pRenderTargetView) g_pRenderTargetView->Release();
        if (g_pSwapChain) g_pSwapChain->Release();
        if (g_pImmediateContext) g_pImmediateContext->Release();
        if (g_pd3dDevice) g_pd3dDevice->Release();

        return 0;
    }