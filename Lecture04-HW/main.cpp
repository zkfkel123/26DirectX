#pragma comment(linker, "/entry:WinMainCRTStartup /subsystem:console") // 콘솔과 윈도우 동시 사용
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <iostream>
#include <vector>
#include <string>
#include <chrono>
#include <thread>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

// ============================================================================
// [전역 변수 설정] DirectX 11 리소스 및 엔진 설정
// ============================================================================
// [중앙 관리 설정] 엔진의 모든 해상도 기준점
struct VideoConfig {
    const int Width = 800;
    const int Height = 600;
} g_Config;

ID3D11Device* g_pd3dDevice = nullptr;
ID3D11DeviceContext* g_pImmediateContext = nullptr;
IDXGISwapChain* g_pSwapChain = nullptr;
ID3D11RenderTargetView* g_pRenderTargetView = nullptr;
ID3D11VertexShader* g_pVertexShader = nullptr;
ID3D11PixelShader* g_pPixelShader = nullptr;
ID3D11InputLayout* g_pInputLayout = nullptr;

bool g_isRunning = true;
bool g_isFullscreen = false;
bool g_fKeyPressed = false; // F키 중복 입력 방지 토글용

struct Vertex {
    float x, y, z;
    float r, g, b, a;
};

// HLSL 셰이더 소스
const char* shaderSource = R"(
struct VS_INPUT { float3 pos : POSITION; float4 col : COLOR; };
struct PS_INPUT { float4 pos : SV_POSITION; float4 col : COLOR; };

PS_INPUT VS(VS_INPUT input) {
    PS_INPUT output;
    output.pos = float4(input.pos, 1.0f);
    output.col = input.col;
    return output;
}

float4 PS(PS_INPUT input) : SV_Target {
    return input.col;
}
)";

// ============================================================================
// [핵심 엔진 구조] Component, GameObject 설계
// ============================================================================

// 1. Component (추상 기저 클래스)
// 모든 기능(이동, 렌더링 등)은 이 클래스를 상속받아야 함.
class Component {
public:
    class GameObject* pOwner = nullptr; // 이 기능이 누구의 것인지 저장
    bool isStarted = 0;  // Start()가 실행되었는지 체크

    virtual void Start() = 0;           // 초기화
    virtual void Input() {}             // 입력 (선택사항)
    virtual void Update(float dt) = 0;  // 로직(필수)
    virtual void Render() {}            // 그리기 (선택사항)
    
    virtual ~Component() {}
};

// 2. GameObject
// 컴포넌트들을 담는 바구니 역할을 함.
class GameObject {
public:
    std::string name;
    float x = 0.0f; // 위치 정보 (Position X)
    float y = 0.0f; // 위치 정보 (Position Y)
    std::vector<Component*> components;

    GameObject(std::string n, float startX, float startY) : name(n), x(startX), y(startY) {}

    // 객체가 죽을 때 담고 있던 컴포넌트들도 메모리에서 해제함
    ~GameObject() {
        for (auto comp : components) {
            delete comp;
        }
    }

    // 새로운 기능을 추가하는 함수
    void AddComponent(Component* pComp) {
        pComp->pOwner = this;
        pComp->isStarted = false;
        components.push_back(pComp);
    }
};

// ============================================================================
// [기능 컴포넌트 구현]
// ============================================================================

// A. 렌더러 컴포넌트: 삼각형 그리기
class TriangleRenderer : public Component {
private:
    ID3D11Buffer* pVBuffer = nullptr;
    Vertex baseVertices[3];

public:
    TriangleRenderer(float r, float g, float b) {
        // 기준점이 되는 로컬 좌표계 삼각형 세팅 (크기 지정)
        baseVertices[0] = { 0.0f,  0.15f, 0.5f, r, g, b, 1.0f };
        baseVertices[1] = { 0.1f, -0.1f,  0.5f, r, g, b, 1.0f };
        baseVertices[2] = { -0.1f, -0.1f,  0.5f, r, g, b, 1.0f };
    }

    void Start() override {
        // [Dynamic Vertex Buffer 생성] 실시간 좌표 변경을 위해 DYNAMIC 속성 사용
        D3D11_BUFFER_DESC bd = {};
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.ByteWidth = sizeof(baseVertices);
        bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

        D3D11_SUBRESOURCE_DATA initData = { baseVertices, 0, 0 };
        g_pd3dDevice->CreateBuffer(&bd, &initData, &pVBuffer);
    }

    void Update(float dt) override {} // 렌더러는 Update 로직 처리 안함

    void Render() override {
        // GPU 메모리에 접근하여 GameObject의 Position(x, y)에 맞춰 정점 이동 (과제 코드 활용)
        D3D11_MAPPED_SUBRESOURCE mapped;
        if (SUCCEEDED(g_pImmediateContext->Map(pVBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            Vertex* v = (Vertex*)mapped.pData;
            for (int i = 0; i < 3; i++) {
                v[i] = baseVertices[i];
                v[i].x += pOwner->x;
                v[i].y += pOwner->y;
            }
            g_pImmediateContext->Unmap(pVBuffer, 0);
        }

        // 파이프라인에 버퍼 세팅 후 그리기
        UINT stride = sizeof(Vertex), offset = 0;
        g_pImmediateContext->IASetVertexBuffers(0, 1, &pVBuffer, &stride, &offset);
        g_pImmediateContext->Draw(3, 0);
    }

    ~TriangleRenderer() {
        if (pVBuffer) pVBuffer->Release();
    }
};

// B. 플레이어 조작 컴포넌트: 입력 및 DeltaTime 이동
class PlayerControl : public Component {
private:
    int keyUp, keyDown, keyLeft, keyRight;
    float speed = 1.2f; // 초당 이동 거리 (DirectX NDC 좌표계 기준 -1.0 ~ 1.0)
    bool isUp, isDown, isLeft, isRight;

public:
    PlayerControl(int u, int d, int l, int r) : keyUp(u), keyDown(d), keyLeft(l), keyRight(r) {
        isUp = isDown = isLeft = isRight = false;
    }

    void Start() override {
        printf("[%s] Control Component Started!\n", pOwner->name.c_str());
    }

    void Input() override {
        isUp = (GetAsyncKeyState(keyUp) & 0x8000);
        isDown = (GetAsyncKeyState(keyDown) & 0x8000);
        isLeft = (GetAsyncKeyState(keyLeft) & 0x8000);
        isRight = (GetAsyncKeyState(keyRight) & 0x8000);
    }

    void Update(float dt) override {
        // [핵심 요구사항] Position = Position + (Velocity * DeltaTime)
        float velocityX = 0.0f;
        float velocityY = 0.0f;

        if (isUp)    velocityY += speed;
        if (isDown)  velocityY -= speed;
        if (isLeft)  velocityX -= speed;
        if (isRight) velocityX += speed;

        pOwner->x += (velocityX * dt);
        pOwner->y += (velocityY * dt);
    }
};

// ============================================================================
// [게임 루프 시스템] GameLoop
// ============================================================================
class GameLoop {
public:
    std::vector<GameObject*> gameWorld;
    std::chrono::high_resolution_clock::time_point prevTime;
    float deltaTime;

    void Initialize() {
        prevTime = std::chrono::high_resolution_clock::now();
        deltaTime = 0.0f;
    }

    void Input() {
        // [시스템 제어 기능] ESC 종료 및 F키 전체화면 토글
        if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) g_isRunning = false;

        if (GetAsyncKeyState('F') & 0x8000) {
            if (!g_fKeyPressed) { // 한 번만 인식되게 처리
                g_isFullscreen = !g_isFullscreen;
                g_pSwapChain->SetFullscreenState(g_isFullscreen, nullptr);
                g_fKeyPressed = true;
            }
        }
        else {
            g_fKeyPressed = false;
        }

        // 컴포넌트 Input 호출
        for (auto obj : gameWorld) {
            for (auto comp : obj->components) {
                comp->Input();
            }
        }
    }

    void Update() {
        // 컴포넌트 Start 호출 (최초 1회)
        for (auto obj : gameWorld) {
            for (auto comp : obj->components) {
                if (!comp->isStarted) {
                    comp->Start();
                    comp->isStarted = true;
                }
            }
        }

        // 컴포넌트 Update 호출 (DeltaTime 반영)
        for (auto obj : gameWorld) {
            for (auto comp : obj->components) {
                comp->Update(deltaTime);
            }
        }
    }

    void Render() {
        // 1. 화면 지우기
        float clearColor[] = { 0.15f, 0.15f, 0.2f, 1.0f };
        g_pImmediateContext->ClearRenderTargetView(g_pRenderTargetView, clearColor);

        // 2. 파이프라인 기본 세팅 (뷰포트, 셰이더, 레이아웃 등)
        g_pImmediateContext->OMSetRenderTargets(1, &g_pRenderTargetView, nullptr);

        D3D11_VIEWPORT vp = { 0, 0, (float)g_Config.Width, (float)g_Config.Height, 0.0f, 1.0f };
        g_pImmediateContext->RSSetViewports(1, &vp);

        g_pImmediateContext->IASetInputLayout(g_pInputLayout);
        g_pImmediateContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pImmediateContext->VSSetShader(g_pVertexShader, nullptr, 0);
        g_pImmediateContext->PSSetShader(g_pPixelShader, nullptr, 0);

        // 3. 컴포넌트들의 Render 그리기 호출
        for (auto obj : gameWorld) {
            for (auto comp : obj->components) {
                comp->Render();
            }
        }

        // 4. 화면 출력 (스왑)
        g_pSwapChain->Present(1, 0); // V-Sync On
    }

    void Run() {
        MSG msg = { 0 };

        // --- [무한 게임 루프] ---
        while (g_isRunning) {
            // [프레임 독립적 이동] PeekMessage 기반의 Non-blocking
            if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) break;
                TranslateMessage(&msg);
                DispatchMessage(&msg);
            }
            else {
                // 시간 관리 DeltaTime 계산
                auto currentTime = std::chrono::high_resolution_clock::now();
                std::chrono::duration<float> elapsed = currentTime - prevTime;
                deltaTime = elapsed.count();
                prevTime = currentTime;

                Input();
                Update();
                Render();
            }
        }
    }

    // [정리] 메모리 해제
    ~GameLoop() {
        for (auto obj : gameWorld) {
            delete obj; // gameobject 소멸자가 컴포넌트들도 지움
        }
    }
};

// ============================================================================
// [WinMain] 진입점 및 DirectX 초기화 세팅
// ============================================================================

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProc(hWnd, message, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {

    // --- 1. 윈도우 생성 ---
    WNDCLASSEXW wcex = { sizeof(WNDCLASSEX) };
    wcex.lpfnWndProc = WndProc;
    wcex.hInstance = hInstance;
    wcex.lpszClassName = L"DX11EngineClass";
    RegisterClassExW(&wcex);

    // [중요] AdjustWindowRect: 우리가 원하는 '그림 영역'이 g_Config 크기가 되도록 
    // 타이틀바와 테두리 두께를 계산하여 전체 창 크기를 역산함.
    RECT rc = { 0, 0, g_Config.Width, g_Config.Height };
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);

    HWND hWnd = CreateWindowW(L"DX11EngineClass", L"과제: Component Based gameObject system",
        WS_OVERLAPPEDWINDOW, 100, 100, rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, hInstance, nullptr);

    ShowWindow(hWnd, nCmdShow);

    // --- 2. DirectX 11 장치 및 스왑체인 초기화 ---
    // --- [DX11 리소스 생성 단계] ---
    DXGI_SWAP_CHAIN_DESC sd = {};
    // [중요] 스왑체인의 버퍼 크기는 곧 '백버퍼'의 물리 해상도임.
    // 중앙 설정값(g_Config)을 사용하여 데이터 일관성을 유지함.
    sd.BufferCount = 1;
    sd.BufferDesc.Width = g_Config.Width;
    sd.BufferDesc.Height = g_Config.Height;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;

    // GPU와 통신할 통로(Device)와 화면(SwapChain)을 생성함.
    D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
        D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, nullptr, &g_pImmediateContext);

    // 렌더 타겟 설정 (도화지 준비)
    ID3D11Texture2D* pBackBuffer = nullptr;
    g_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&pBackBuffer);
    g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_pRenderTargetView);
    pBackBuffer->Release();  // 뷰를 생성했으므로 원본 텍스트는 바로 해제 (중요!)

    // --- 3. 셰이더 및 Input Layout 생성 ---
    ID3DBlob* vsBlob, * psBlob;
    D3DCompile(shaderSource, strlen(shaderSource), nullptr, nullptr, nullptr, "VS", "vs_4_0", 0, 0, &vsBlob, nullptr);
    D3DCompile(shaderSource, strlen(shaderSource), nullptr, nullptr, nullptr, "PS", "ps_4_0", 0, 0, &psBlob, nullptr);

    g_pd3dDevice->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &g_pVertexShader);
    g_pd3dDevice->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &g_pPixelShader);

    //정점의 데이터 형식을 정의 (IA 단계에 알려줌)
    D3D11_INPUT_ELEMENT_DESC layout[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    g_pd3dDevice->CreateInputLayout(layout, 2, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &g_pInputLayout);
    vsBlob->Release(); psBlob->Release(); // 컴파일용 임시 메모리 해제

    // --- 4. 게임 엔진 조립 및 실행 ---
    GameLoop gLoop;
    gLoop.Initialize();

    // Player 1 세팅 (파란색 계열, 위치 -0.5, 방향키 이동)
    GameObject* player1 = new GameObject("Player1", -0.5f, 0.0f);
    player1->AddComponent(new TriangleRenderer(0.1f, 0.3f, 0.9f));
    player1->AddComponent(new PlayerControl(VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT));
    gLoop.gameWorld.push_back(player1);

    // Player 2 세팅 (붉은색 계열, 위치 +0.5, WASD 이동)
    GameObject* player2 = new GameObject("Player2", 0.5f, 0.0f);
    player2->AddComponent(new TriangleRenderer(0.9f, 0.2f, 0.2f));
    player2->AddComponent(new PlayerControl('W', 'S', 'A', 'D'));
    gLoop.gameWorld.push_back(player2);

    // 엔진 루프 진입
    gLoop.Run();

    // --- 5. 자원 정리 (메모리 누수 방지) ---
    if (g_pInputLayout) g_pInputLayout->Release();
    if (g_pPixelShader) g_pPixelShader->Release();
    if (g_pVertexShader) g_pVertexShader->Release();
    if (g_pRenderTargetView) g_pRenderTargetView->Release();
    if (g_pSwapChain) g_pSwapChain->Release();
    if (g_pImmediateContext) g_pImmediateContext->Release();
    if (g_pd3dDevice) g_pd3dDevice->Release();

    return 0;
}