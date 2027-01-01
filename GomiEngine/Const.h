#pragma once

#define PI 3.14159265359
const int MAX_ENTITIES = 5000;

const int TARGET_FPS = 60; //World を1秒に進める歩数と、表示の目標
const int MAX_CATCHUP_STEPS = 3; //遅れた時に1表示で余分に進める歩数の上限。残りは捨てる
