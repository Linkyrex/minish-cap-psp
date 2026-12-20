#pragma once
/* Shared by the game and the kernel module in psp/buttons. */
typedef struct SharedButtons {
    volatile unsigned int run, buttons;
    int gameThread;
} SharedButtons;
