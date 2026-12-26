#pragma once

/* The files of forgedcc_relief_tests. Each returns its failures, or -1 for a case it doesn't have. */

int runNormalMapCase(const char *which, bool hardware);
int runReliefLightCase(const char *which, bool hardware);
int runReliefFrameCase(const char *which, bool hardware);
int runBumpStepCase(const char *which, bool hardware);
int runBumpCase(const char *which, bool hardware);
int runBumpStackCase(const char *which, bool hardware);
int runDistanceCase(const char *which, bool hardware);
