#include <gtest/gtest.h>

#include "render/GpuLoadGovernor.h"

using namespace vt;

TEST(GpuLoadGovernor, LowersOneLevelPerSlowSubmissionAndRecoversWhenCalm) {
    GpuLoadGovernor load;
    EXPECT_TRUE(load.BeginFrame(0.0, 0, 0.0));
    load.OnCompleted(0.02, 0.0); // fast
    EXPECT_EQ(load.Level(), GpuLoadLevel::Full);
    EXPECT_FLOAT_EQ(load.ParticleFraction(), 1.0f);

    load.OnCompleted(1.4, 1.0); // 400 ms
    EXPECT_EQ(load.Level(), GpuLoadLevel::FewerParticles);
    EXPECT_FLOAT_EQ(load.ParticleFraction(), load.Settings().fewerParticles);
    EXPECT_TRUE(load.TakeChange().has_value());
    EXPECT_FALSE(load.TakeChange().has_value()); // once

    load.OnCompleted(2.6, 2.0); // submitted after the change: counts
    EXPECT_EQ(load.Level(), GpuLoadLevel::NoParticles);
    EXPECT_FLOAT_EQ(load.ParticleFraction(), 0.0f);
    load.OnCompleted(3.6, 3.0);
    EXPECT_EQ(load.Level(), GpuLoadLevel::NoShadows);
    EXPECT_FALSE(load.ShadowsAllowed());
    EXPECT_TRUE(load.LocalLightsAllowed());
    load.OnCompleted(4.6, 4.0);
    EXPECT_EQ(load.Level(), GpuLoadLevel::NoLocalLights);
    EXPECT_FALSE(load.LocalLightsAllowed());
    load.OnCompleted(5.6, 5.0);
    EXPECT_EQ(load.Level(), GpuLoadLevel::NoLocalLights); // the lightest
    EXPECT_EQ(load.SlowCount(), 5u);

    // Calm: one level back after the recovery time (longer after repeated lowering).
    f64 now = 6.0;
    while (load.Level() == GpuLoadLevel::NoLocalLights && now < 200.0) {
        load.OnCompleted(now + 0.01, now);
        load.BeginFrame(now + 0.01, 0, 0.0);
        now += 0.5;
    }
    EXPECT_EQ(load.Level(), GpuLoadLevel::NoShadows);
    EXPECT_GT(now - 6.0, load.Settings().recoverSeconds);
}

TEST(GpuLoadGovernor, ReactsToWorkStillRunningOnce) {
    GpuLoadGovernor load;
    EXPECT_TRUE(load.BeginFrame(10.0, 1, 10.0));
    EXPECT_TRUE(load.BeginFrame(10.1, 1, 10.0));
    EXPECT_EQ(load.Level(), GpuLoadLevel::Full);
    // Still unfinished after 300 ms: lower before it finishes, once for this stall.
    load.BeginFrame(10.3, 2, 10.0);
    EXPECT_EQ(load.Level(), GpuLoadLevel::FewerParticles);
    load.BeginFrame(10.8, 2, 10.0);
    EXPECT_EQ(load.Level(), GpuLoadLevel::FewerParticles);
    // It finishes late: made under the old level, so no second step.
    load.OnCompleted(11.0, 10.0);
    EXPECT_EQ(load.Level(), GpuLoadLevel::FewerParticles);
}

TEST(GpuLoadGovernor, LimitsWorkInFlight) {
    GpuLoadGovernor load;
    const u32 limit = load.Settings().maxInFlight;
    EXPECT_TRUE(load.BeginFrame(1.0, limit - 1, 1.0));
    EXPECT_FALSE(load.BeginFrame(1.01, limit, 1.0));
    EXPECT_EQ(load.WaitedFrames(), 1u);
}

TEST(GpuLoadGovernor, OffKeepsFullRenderingAndAdaptiveBudgetScalesParticles) {
    GpuLoadGovernor load;
    load.SetEnabled(false);
    load.OnCompleted(1.5, 1.0);
    EXPECT_EQ(load.Level(), GpuLoadLevel::Full);
    EXPECT_EQ(load.SlowCount(), 1u);

    load.SetAdaptiveParticles(true, 0.02);
    for (int i = 0; i < 10; ++i) {
        load.OnCompleted(2.0 + i + 0.04, 2.0 + i); // 40 ms, over the 20 ms target
    }
    const f32 low = load.ParticleFraction();
    EXPECT_LT(low, 0.2f);
    for (int i = 0; i < 100; ++i) {
        load.OnCompleted(20.0 + i + 0.005, 20.0 + i);
    }
    EXPECT_GT(load.ParticleFraction(), low);
    EXPECT_LE(load.ParticleFraction(), 1.0f);
    const usize last = (load.HistoryStart() + GpuLoadGovernor::kHistory - 1) % GpuLoadGovernor::kHistory;
    EXPECT_NEAR(load.History()[last], 5.0f, 0.01f);
}
