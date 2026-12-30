//===- llvm/Support/ExponentialBackoff.h ------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "llvm/Support/ExponentialBackoff.h"
#include "llvm/Support/RandomNumberGenerator.h"
#include <thread>

using namespace llvm;

bool ExponentialBackoff::waitForNextAttempt() {
  auto Now = std::chrono::steady_clock::now();
  if (Now >= EndTime)
    return false;

  duration CurMaxWait = std::min(MinWait * CurrentMultiplier, MaxWait);
  std::uniform_int_distribution<uint64_t> Dist(MinWait.count(),
                                               CurMaxWait.count());
  // Use random_device directly instead of a PRNG as uniform_int_distribution
  // often only takes a few samples anyway.
#if !defined(_LIBCPP_HAS_RANDOM_DEVICE) || _LIBCPP_HAS_RANDOM_DEVICE
  duration WaitDuration = std::min(duration(Dist(RandDev)), EndTime - Now);
#else
  // Jitter is a scheduling optimization, not a source of security entropy.
  // If the OS cannot provide a seed, wait at the upper bound rather than
  // inventing random bytes or preventing the retry.
  uint64_t Seed;
  duration WaitDuration = CurMaxWait;
  if (!getRandomBytes(&Seed, sizeof(Seed))) {
    std::mt19937_64 Generator(Seed);
    WaitDuration = duration(Dist(Generator));
  }
  WaitDuration = std::min(WaitDuration, EndTime - Now);
#endif
  if (CurMaxWait < MaxWait)
    CurrentMultiplier *= 2;
  std::this_thread::sleep_for(WaitDuration);
  return true;
}
