#include "RPS_Logic.h"
#include "Board.h"
#include "timers.h"
#include "pwm.h"
#include "ADC.h"
#include <stdio.h>

int main(void)
{
    RPSGame_Init();

    while (1)
    {
        RPSGame_Update();
    }

    return 0;
}