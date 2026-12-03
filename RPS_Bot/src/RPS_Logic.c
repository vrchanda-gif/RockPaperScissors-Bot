#include "RPS_Logic.h"
#include "Board.h"
#include "pwm.h"
#include "timers.h"
#include "ADC.h"
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>

/* =========================
   Types
   ========================= */

typedef enum {
    STATE_STANDBY = 0,
    STATE_PLAY_START,
    STATE_COUNTDOWN,
    STATE_PRETHROW,
    STATE_THROW_WINDOW,
    STATE_DECIDE_WINNER,
    STATE_GAME_WIN,
    STATE_GAME_LOSE
} RPS_State_t;

typedef enum {
    THROW_NONE = 0,
    THROW_ROCK,
    THROW_PAPER,
    THROW_SCISSORS
} Throw_t;

typedef struct {
    RPS_State_t state;
    Throw_t playerThrow;
    Throw_t robotThrow;
    uint8_t playerScore;
    uint8_t robotScore;
    uint8_t beepCount;
    uint8_t robotThrowCommitted;
    uint32_t stateStartTime;
} RPS_Game_t;


                /*                          SERVO  FUNCTIONALITY                           */


#define SERVO_MIN_US  500
#define SERVO_MAX_US  2500
#define ARR_50HZ      19999

// Set angle for servo 1 (PWM_0 = TIM1_CH1 = PA8)
//USED FOR PAPER(0 Degrees), ROCK(180 degrees),SCISSORS(180 degrees)
static void Servo1_SetAngle(float angle)
{
    if (angle < 0.0f)   angle = 0.0f;
    if (angle > 180.0f) angle = 180.0f;
    uint32_t pulse = SERVO_MIN_US +
        (uint32_t)((angle / 180.0f) * (SERVO_MAX_US - SERVO_MIN_US));
    TIM1->CCR1 = pulse;
    printf("S1: %3.0f deg | %lu us\r\n", angle, pulse);
}


// Set angle for servo 2 (PWM_4 = TIM4_CH1 = PB6)
// PAPER(0 degrees), ROCK(180 degrees), SCISSORS(0 degrees)
static void Servo2_SetAngle(float angle)
{
    if (angle < 0.0f)   angle = 0.0f;
    if (angle > 180.0f) angle = 180.0f;
    uint32_t pulse = SERVO_MIN_US +
        (uint32_t)((angle / 180.0f) * (SERVO_MAX_US - SERVO_MIN_US));
    TIM4->CCR1 = pulse;
    printf("S2: %3.0f deg | %lu us\r\n", angle, pulse);
}

                /*                          FLEX SENSOR FUNCTIONALITY                    */

//NOTE: We are Not Using angle . Instead we are just reading RAW values from ADC_0 and ADC_1.
// 
// ADC_0 = Middle Finger 
// ADC_1 = Ring Finger 
// ROCK: (Both flex sensors are folded) ADC_0 = 1.5k-1.6k    |    ADC_1= 1.3k
//PAPER: {Both Flex Sesnosrs are Straight) } ADC_0 = 2.0k-2.5k     |    ADC_1 = 2.0k-2.4k
//SCISSORS:(Only ADC_1 is Bent, and ADC_0 is Straight) ADC_0 = 2.0-2.5k   |    ADC_1 = 1.5k-1.8k
#define FLEX_ZERO_MIN           25000.0f    //tested for closed and open glove for flex sensor thresholds
#define FLEX_ZERO_MAX           30000.0f

#define FLEX_NINETY_MIN       55000.0f
#define FLEX_NINETY_MAX       85000.0f

#define SERVO_LEAD_TIMING_MS 250


#define THROW_WINDOW_MS       800



static RPS_Game_t game;



static void Hardware_Init(void)
{
    BOARD_Init();
    TIMER_Init();
    PWM_Init();
    PWM_AddPin(PWM_0);
    PWM_AddPin(PWM_1);
    PWM_AddPin(PWM_2);

}


static float ReadFlex1Angle(void)
{
    
    uint16_t flex1 = ADC_Read(ADC_0);
    return flex1;
}

static float ReadFlex2Angle(void)
{
    uint16_t flex2 = ADC_Read(ADC_1);
    return flex2;
}

static void PlayIntroTune(void)
{
    PWM_SetDutyCycle(PWM_0, 0);
    PWM_SetDutyCycle(PWM_1, 0);

    PWM_SetDutyCycle(PWM_2, 50);
    PWM_SetFrequency(500);
    HAL_Delay(10);
    PWM_SetFrequency(200);
    HAL_Delay(10);
    PWM_SetFrequency(100);
    HAL_Delay(10);
    printf("Intro tune\n");
    HAL_Delay(50);
}

static void PlayBeep(void)
{
    PWM_SetDutyCycle(PWM_0, 0);
    PWM_SetDutyCycle(PWM_1, 0);

    PWM_SetDutyCycle(PWM_2, 50);
    PWM_SetFrequency(500);
    HAL_Delay(10);
    PWM_SetDutyCycle(PWM_2, 0);

    printf("Beep\n");
    HAL_Delay(50);
}

static void PlayWinTune(void)
{
    PWM_SetDutyCycle(PWM_0, 0);
    PWM_SetDutyCycle(PWM_1, 0);

    PWM_SetDutyCycle(PWM_2, 50);
    PWM_SetFrequency(1000);
    HAL_Delay(80);
    PWM_SetDutyCycle(PWM_2, 0);

    printf("Win tune\n");
    HAL_Delay(50);
}

static void PlayLoseTune(void)
{
    PWM_SetDutyCycle(PWM_0, 0);
    PWM_SetDutyCycle(PWM_1, 0);

    PWM_SetDutyCycle(PWM_2, 50);
    PWM_SetFrequency(150);
    HAL_Delay(10);
    PWM_SetDutyCycle(PWM_2, 0);

    printf("Lose tune\n");
    HAL_Delay(50);
}

static void SetRobotHandPose(Throw_t t) //change function to set servos w degres, 0 to 180
{
    
    switch (t) {
        case THROW_ROCK:
            //ROCK
            Servo1_SetAngle(180);
            Servo2_SetAngle(180);
            printf("Robot throws ROCK\n");
            break;
        case THROW_PAPER:
            //PAPER
            Servo1_SetAngle(0);
            Servo2_SetAngle(0);
            printf("Robot throws PAPER\n");
            break;
        case THROW_SCISSORS:
            //SCISSORS
            Servo1_SetAngle(180);
            Servo2_SetAngle(0);
            printf("Robot throws SCISSORS\n");
            break;
        default:
            break;
    }
}



static const char *StateName(RPS_State_t state)
{
    switch (state) {
        case STATE_STANDBY:      return "STANDBY";
        case STATE_PLAY_START:   return "PLAY_START";
        case STATE_COUNTDOWN:    return "COUNTDOWN";
        case STATE_PRETHROW:     return "PRETHROW";
        case STATE_THROW_WINDOW: return "THROW_WINDOW";
        case STATE_DECIDE_WINNER:return "DECIDE_WINNER";
        case STATE_GAME_WIN:     return "GAME_WIN";
        case STATE_GAME_LOSE:    return "GAME_LOSE";
        default:                 return "UNKNOWN";
    }
}

static const char *ThrowName(Throw_t t)
{
    switch (t) {
        case THROW_ROCK:     return "ROCK";
        case THROW_PAPER:    return "PAPER";
        case THROW_SCISSORS: return "SCISSORS";
        default:             return "NONE";
    }
}

static void ChangeState(RPS_State_t newState)
{
    game.state = newState;
    game.stateStartTime = Timers_GetMilliSeconds();
    printf("STATE -> %s\n", StateName(newState));
}

static void ResetGame(void)
{
    game.playerScore = 0;
    game.robotScore = 0;
    game.playerThrow = THROW_NONE;
    game.robotThrow = THROW_NONE;
    game.beepCount = 0;
    game.robotThrowCommitted = 0;
}

static int IsNearZero(float angle)
{
    return (angle >= FLEX_ZERO_MIN && angle <= FLEX_ZERO_MAX);
}

static int IsNearNinety(float angle)
{
    return (angle >= FLEX_NINETY_MIN && angle <= FLEX_NINETY_MAX);
}

static int StartGestureDetected(void)
{
    float flex2 = ReadFlex2Angle();
    return IsNearZero(flex2);
}

static Throw_t DetectPlayerThrow(float flex1, float flex2)
{
    if (IsNearNinety(flex1) && IsNearNinety(flex2)) {
        return THROW_ROCK;
    }

    if (IsNearZero(flex1) && IsNearZero(flex2)) {
        return THROW_PAPER;
    }

    if (IsNearZero(flex1) && IsNearNinety(flex2)) {
        return THROW_SCISSORS;
    }

    return THROW_NONE;
}

static Throw_t GenerateRobotThrow(void)
{
    int r = rand() % 3;

    switch (r) {
        case 0: return THROW_ROCK;
        case 1: return THROW_PAPER;
        case 2: return THROW_SCISSORS;
        default: return THROW_ROCK;
    }
}

static int DetermineWinner(Throw_t player, Throw_t robot)
{
    /* 0 = tie, 1 = player wins, 2 = robot wins */

    if (player == robot) {
        return 0;
    }

    if ((player == THROW_ROCK     && robot == THROW_SCISSORS) ||
        (player == THROW_PAPER    && robot == THROW_ROCK) ||
        (player == THROW_SCISSORS && robot == THROW_PAPER)) {
        return 1;
    }

    return 2;
}


void RPSGame_Init(void)
{
    Hardware_Init();
    ResetGame();


    HAL_Delay(50);

    ChangeState(STATE_STANDBY);
}

void RPSGame_Update(void)
{
    uint32_t now = Timers_GetMilliSeconds();

    switch (game.state) {

        case STATE_STANDBY:
            if (StartGestureDetected()){
                srand(Timers_GetMilliSeconds());
                ResetGame();
                PlayIntroTune();
                ChangeState(STATE_PLAY_START);
            }
            break;

        case STATE_PLAY_START:
            if ((now - game.stateStartTime) >= 100){ //50 ms delay for beep to play
                game.beepCount = 1;
                game.robotThrowCommitted = 0;
                PlayBeep();
                ChangeState(STATE_COUNTDOWN);
            }
            break;

        case STATE_COUNTDOWN:
            if ((now - game.stateStartTime) >= 100){ //50 ms delay for sound

                if (game.beepCount < 3){
                    PlayBeep();
                    game.beepCount++;
                    game.stateStartTime = now;
                }
                else {
                    if(!game.robotThrowCommitted){
                        game.robotThrow = GenerateRobotThrow();
                        game.robotThrowCommitted = 1;
                        printf("Robot committed: %s\n", ThrowName(game.robotThrow));    //need to commit at beep 3 before final throw so we can actuate in time
                    }
                    SetRobotHandPose(game.robotThrow);
                    ChangeState(STATE_PRETHROW);
                }
            }
            break;
        case STATE_PRETHROW:
            if ((now - game.stateStartTime) >= SERVO_LEAD_TIMING_MS){
                //robot at throw pos by final beep
                PlayBeep();
                game.playerThrow = THROW_NONE;
                ChangeState(STATE_THROW_WINDOW);
            }
            break;
        case STATE_THROW_WINDOW: {
            float flex1 = ReadFlex1Angle();
            float flex2 = ReadFlex2Angle();
            Throw_t detected = DetectPlayerThrow(flex1, flex2);

            /* Keep latest valid throw during capture window */
            if (detected != THROW_NONE) {
                game.playerThrow = detected;
            }

            if ((now - game.stateStartTime) >= THROW_WINDOW_MS) {
                printf("Player throw: %s\n", ThrowName(game.playerThrow));
                printf("Robot throw: %s\n", ThrowName(game.robotThrow));
                ChangeState(STATE_DECIDE_WINNER);
            }
            break;
        }

        case STATE_DECIDE_WINNER:{
            int winner;

            //if invalid player throw just replay round
            if (game.playerThrow == THROW_NONE){
                printf("Invalid player throw, replaying round\n");
                game.beepCount = 1;
                game.robotThrowCommitted = 0;
                PlayBeep();
                ChangeState(STATE_COUNTDOWN);
                break;
            }

            winner = DetermineWinner(game.playerThrow, game.robotThrow);

            if (winner == 0) {
                printf("Tie round\n");
            } else if (winner == 1) {
                game.playerScore++;
                PlayWinTune();
                printf("Player wins round\n");
            } else {
                game.robotScore++;
                PlayLoseTune();
                printf("Robot wins round\n");
            }

            printf("Score -> Player: %d  Robot: %d\n",
                   game.playerScore, game.robotScore);

            if (game.playerScore >= 2) {
                PlayWinTune();
                PlayWinTune();
                ChangeState(STATE_GAME_WIN);
            } else if (game.robotScore >= 2) {
                PlayLoseTune();
                PlayLoseTune();
                ChangeState(STATE_GAME_LOSE);
            } else {
                game.playerThrow = THROW_NONE;
                game.robotThrow = THROW_NONE;
                game.beepCount = 1;
                game.robotThrowCommitted = 0;

                PlayBeep();
                ChangeState(STATE_COUNTDOWN);
            }
            break;
        }

        case STATE_GAME_WIN:
            if ((now - game.stateStartTime) >= 200){
                ResetGame();
                ChangeState(STATE_STANDBY);
            }
            break;

        case STATE_GAME_LOSE:
            if ((now - game.stateStartTime) >= 200) {
                ResetGame();
                ChangeState(STATE_STANDBY);
            }
            break;

        default:
            ResetGame();
            ChangeState(STATE_STANDBY);
            break;
    }
}
