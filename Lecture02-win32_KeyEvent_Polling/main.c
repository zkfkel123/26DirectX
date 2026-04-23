/* 교수님 작성 주석
- [실습 주제 : GetAsyncKeyState를 이용한 실시간 키 폴링]
- 1. 0x8000(이진수 : 1000 0000 0000 0000)
- GetAsyncKeyState의 리턴값 중 '현재 키가 눌림'을 나타내는 상태 비트임
- & 연산을 통해 이 비트가 켜져있는지 확인하면 실시간 입력감지가 가능함.
- 2. 왜 0x8001이나 1이 아닌 0x8000인가?
- 하위 비트는 시스템마다 동작이 달라 신뢰할 수 없음
- 게임 엔진의 표준은 항상 0x8000(최상위비트)를 체크하는 것임

- [os 입출력(i/o) 모델 심화학습]
- 1. Shnchronous Blocking I/O (가장 고전적방식)
- 데이터가 올 때까지 스레드가 잠들고(sleep), 데이터가 오면 깨어나서 읽음
- 게임 엔진에서는 화면이 멈추므로 사용 금지

- 2. Synchronous Non-blokcing I/O (현 주차 실습 방식: Polling)
- 데이터가 없어도 즉시 리턴, 대신 내가 직접 계속 물어봐야함 (Polling)
- GetAsyncKeyState()가 이 방식임. "지금 상태 어때?" -> 안눌림(즉시리턴)

- 3. Asynchronous Non-blocking I/O (가장 진보된 방식)
- OS에게 "키 눌리면 나한테 알려줘(callback)"라고 던져두고 내 할 일 함.
- 유저 모드와 커널 모드 사이의 오버헤드가 가장적음

 * ==============================================================================
 * [윈도우 입력 시스템과 OS I/O 모델]
 * ==============================================================================
 * 1. GetKeyState vs GetAsyncKeyState
 * - GetKeyState: '메시지 큐' 기반. 윈도우 메시지가 처리된 시점의 키 상태를 가져옴. (동기적)
 * - GetAsyncKeyState: 메시지 큐 무시. 호출한 '이 순간' 하드웨어의 실제 상태를 찌름. (비동기적)
 * - 게임 엔진에서는 인풋 렉을 최소화하기 위해 'Async' 버전을 선호함.
 * 
 * 2. 왜 0x8000 (1000 0000 0000 0000) 인가?
 * - 리턴값은 16비트 정수(short)임.
 * - 최상위 비트(MSB): 현재 키가 눌려 있는가? (1 = 눌림, 0 = 안눌림)
 * - 최하위 비트(LSB): 지난 호출 이후 키가 한 번이라도 눌렸었는가? (신뢰도 낮음)
 * - 그래서 '& 0x8000' 연산을 통해 "다른 비트는 다 무시하고, '지금 눌림' 상태인지만 보겠다"는 뜻임.
 * 
 * 3. 키 상태 판별 로직 (논리 구조)
 * - Key Down (현재 누름): (GetAsyncKeyState(vk) & 0x8000) 이 '참'인 경우.
 * - Key Up (현재 뗌): (GetAsyncKeyState(vk) & 0x8000) 이 '거짓'인 경우.
 * - 0x8001을 안 쓰는 이유: 윈도우 OS 환경에 따라 LSB(0x0001)의 동작이 일관되지 않음.
 *   따라서 순수하게 '지금 이 순간의 물리적 상태'만 체크하려면 0x8000 마스킹이 가장 안전함.
 *
 * 4. 심화: 눌림(Down)과 뗌(Up)의 코드 처리
 * - 단순 체크: if (GetAsyncKeyState(VK_SPACE) & 0x8000) -> 스페이스바 눌림.
 * - 엣지 검출(Edge Detection): 이전 프레임 상태와 비교하여 '방금 눌림' 혹은 '방금 뗌' 구현.
 * - [이전: Up / 현재: Down] -> OnKeyDown (이벤트 발생)
 * - [이전: Down / 현재: Down] -> OnKeyPress (유지 중)
 * - [이전: Down / 현재: Up] -> OnKeyUp (이벤트 발생)
 * 
 * --------------------------------------------------------------------------------------------------
 * 상태	        리턴값(16진수)	비트 구조 (MSB...LSB)	비고
 * --------------------------------------------------------------------------------------------------
 * 안 눌림	    0x0000	        0000 0000 0000 0000	    평상시
 * 방금 눌림    0x8001	        1000 0000 0000 0001	    현재 눌려 있고, 이전 호출 이후 변화 있음
 * 누르고 있음	0x8000	        1000 0000 0000 0000	    현재 눌려 있고, 이전 호출에서도 눌려 있었음
 * 방금 뗌	    0x0001	        0000 0000 0000 0001	    현재는 뗐지만, 이전 호출 이후 눌린 적 있음
 * 
 * ==============================================================================
 */
 

#include <windows.h>
#include <stdio.h>

 // 간단한 좌표 구조체
typedef struct 
{ 
    float x, y; 
}Point;

int main() {
    printf("=== [Input System Deep Dive] ===\n");
    printf("Control: W, A, S, D | Exit: ESC\n");
    printf("Check out the MSB (0x8000) logic in comments.\n\n");

    Point player = { 10.0f, 10.0f };
    int isRunning = 1;

    // --- [Real-time Game Loop] ---
    while (isRunning) { 
        // 1. [Non-blocking Polling]
        // 메시지 큐를 기다리지 않고 OS 커널의 입력 버퍼 상태를 직접 읽음.
        short escState = GetAsyncKeyState(VK_ESCAPE); //Esc 키가 눌렸는지 폴링(탈출조건)
        if (escState & 0x8000) isRunning = 0;

        // 2. [Async Input Processing]
        float speed = 0.5f;

        // 0x8000 비트가 켜져 있는지(1인지) 확인하여 현재 눌림 상태를 판단
        // delta사용도가능, update(눌림, 속도계산 등)
        if (GetAsyncKeyState('W') & 0x8000) player.y -= speed;
        if (GetAsyncKeyState('S') & 0x8000) player.y += speed;
        if (GetAsyncKeyState('A') & 0x8000) player.x -= speed;
        if (GetAsyncKeyState('D') & 0x8000) player.x += speed;

        // 3. [Rendering - Console version]
        // 화면을 지우고 좌표에 플레이어(*) 출력 (실제 엔진의 Render 단계)
        system("cls");
        printf("Player Info: X:%.1f, Y:%.1f\n", player.x, player.y);
        printf("Raw 'A' State: 0x%04X\n", (unsigned short)GetAsyncKeyState('A'));

        // 좌표에 맞춰 빈칸 출력 (간이 렌더링)
        for (int i = 0; i < (int)player.y; i++) printf("\n");
        for (int i = 0; i < (int)player.x; i++) printf(" ");
        printf("★"); // 우리들의 육망성(별) 대신 별 문자 출력

        // 4. [Frame Synchronization]
        // 너무 빠르면 안 보이니 30ms 정도 쉬어줌 (OS에게 CPU를 양보하는 Non-blocking의 미덕)
        Sleep(30);
    }

    printf("\nGame Over. 모든 자원을 안전하게 반납했습니다.\n");
    return 0;
}