#include "multitimer.h"

#include "state/ready_state.h"
#include "state/done_state.h"

using namespace ModFirmWare;

#define LOGTAG "timer"

// Definition of the static member
MultiTimer::TimerBinding MultiTimer::timerBinding[MAX_ESP32_NUM_TIMERS] = {};

TimerMileStone::TimerMileStone(MultiTimer *timer, time_t time, String name, bool backwards)
    : timer(timer), time(0), name(name)
//****************************************************************************************
{
  this->time = (backwards) ? timer->getDuration() - time : time;
}

MultiTimer::MultiTimer(time_t shortPeriod, time_t longPeriod)
    : duration(0), shortPeriod(shortPeriod), longPeriod(longPeriod), milestones(), currentMilestone(milestones.end()),
      onFinish(NULL), onMileStone(NULL), onPeriod(NULL), onReset(NULL), onPause(NULL),
      state(new TimerReadyState()), elapsed(0), reference(0), lastTimeStamp(0),
      milestoneReference(0), nextEventTime(0), triggered(false)
//****************************************************************************************
{
}

MultiTimer::~MultiTimer()
//****************************************************************************************
{
#ifdef ESP32
  dettach(this);
#endif
  if (nullptr != state)
  {
    delete state;
  }
  clear();
}

bool MultiTimer::setup(Application *app)
//****************************************************************************************
{
  return Component::setup(app);
}

#ifdef ESP32
void MultiTimer::loop()
//****************************************************************************************
{
  if (triggered)
  {
    triggered = false;

    if (milestones.end() != currentMilestone)
    {
#ifdef DEVELOPMENT
      logger->debug(LOGTAG, "Milstone triggered at %d", MULTITIMER_TIMING());
#endif
      if ((NULL != onMileStone) && (!onMileStone(currentMilestone->name.c_str(), MULTITIMER_TIMING() - reference)))
      {
        reset();
      }

      elapsed = currentMilestone->time;
      currentMilestone++;
      timeNextMilesStone();
    }
    else
    {
      elapsed = 0;
      reference = 0;
      currentMilestone = milestones.end();
      clear();
      dettach(this);

      if (NULL != onFinish)
      {
        onFinish(MULTITIMER_TIMING() - reference);
      }
      setState(new TimerDoneState());
    }
  }

  state->checkPeriods(this);
}

#else
void MultiTimer::loop()
//****************************************************************************************
{
}
#endif

void MultiTimer::setDuration(time_t duration)
//****************************************************************************************
{
  this->duration = duration;
}

time_t MultiTimer::addMileStoneAfterStart(time_t millisAfterStart, String caption)
//****************************************************************************************
{
  return addMilestone(millisAfterStart, caption, false);
}

time_t MultiTimer::addMileStoneBeforeEnd(time_t millisBeforeEnd, String caption)
//****************************************************************************************
{
  return addMilestone(millisBeforeEnd, caption, true);
}

void MultiTimer::setPeriodCallback(PeriodicCallBack cb)
//****************************************************************************************
{
  onPeriod = cb;
}

void MultiTimer::setMileStoneCallback(MileStoneCallBack cb)
//****************************************************************************************
{
  onMileStone = cb;
}

void MultiTimer::setFinishedCallback(SimpleCallBack cb)
//****************************************************************************************
{
  onFinish = cb;
}

void MultiTimer::setResetCallback(SimpleCallBack cb)
//****************************************************************************************
{
  onReset = cb;
}

void MultiTimer::setPauseCallback(SimpleCallBack cb)
//****************************************************************************************
{
  onPause = cb;
}

void MultiTimer::start()
//****************************************************************************************
{
  state->start(this);
}

time_t MultiTimer::pause()
//****************************************************************************************
{
  return state->pause(this);
}

time_t MultiTimer::resume()
//****************************************************************************************
{
  state->resume(this);
  return elapsed;
}

time_t MultiTimer::reset(bool startImmidiately)
//****************************************************************************************
{

#ifdef ESP32
  dettach(this);
#else
#endif

  time_t t = MULTITIMER_TIMING() - reference;

  elapsed = 0;
  reference = 0;
  currentMilestone = milestones.end();

  if (NULL != onReset)
  {
    onReset(MULTITIMER_TIMING());
  }

  if (startImmidiately)
  {
    start();
  }
  else
  {
    setState(new TimerReadyState());
  }

  return t;
}

void MultiTimer::setState(TimerState *newState)
//****************************************************************************************
{
  if (nullptr != state)
  {
    delete state;
  }
  state = newState;
}

void MultiTimer::startTimer()
//****************************************************************************************
{
  if (0 < milestones.size())
  {
    currentMilestone = milestones.begin();
  }
  else
  {
    currentMilestone = milestones.end();
  }

  elapsed = 0;
  reference = MULTITIMER_TIMING();
  timeNextMilesStone();

  if (NULL != onStart)
  {
    onStart(MULTITIMER_TIMING());
  }
}

time_t MultiTimer::addMilestone(time_t time, String name, bool backwards)
//****************************************************************************************
{
  TimerMileStone ms(this, time, name, backwards);
  milestones.push_back(ms);
  milestones.sort();

  return ms.time;
}

void MultiTimer::clear()
//****************************************************************************************
{
  milestones.clear();
}

void MultiTimer::timeNextMilesStone()
//****************************************************************************************
{
  milestoneReference = MULTITIMER_TIMING();
  nextEventTime =
      ((currentMilestone == milestones.end()) ? duration : currentMilestone->time) - (milestoneReference - reference);

  if (0 < nextEventTime)
  {
#ifdef ESP32
    auto t = attach(this, nextEventTime);
    if (NULL == t)
    {
      logger->warn(LOGTAG, "Could not attach timer to a HW timer");
    }
#else
#endif
  }

#ifdef DEVELOPMENT
  if (currentMilestone != milestones.end())
  {
    logger->debug(LOGTAG, "Next milestone is %s at timestamp %d", currentMilestone->name, currentMilestone->time);
  }
  logger->debug(LOGTAG, "Setting timer event in %d at %d (elapsed = %d)", nextEventTime, MULTITIMER_TIMING(), elapsed);
#endif
}

void MultiTimer::checkPeriods()
//****************************************************************************************
{
  time_t now = MULTITIMER_TIMING();
  if (now <= lastTimeStamp)
  {
    return;
  }

  time_t elapsedTime = now - reference;
  time_t remaining = duration - elapsed;
  time_t remainingToMilestone = (nextEventTime + milestoneReference) - now;

  if ((0 == (now % shortPeriod)) && (NULL != onPeriod))
  {
    onPeriod(periodtype_t::SHORT, now, elapsedTime, remaining, remainingToMilestone);
  }

  if ((0 == (now % longPeriod)) && (NULL != onPeriod))
  {
    onPeriod(periodtype_t::LONG, now, elapsedTime, remaining, remainingToMilestone);
  }
  lastTimeStamp = now;
}

#if ESP_ARDUINO_VERSION_MAJOR >= 3
void MultiTimer::timerHandler(void *timer)
{
  static_cast<MultiTimer *>(timer)->triggered = true;
}

esp_timer_handle_t MultiTimer::attach(MultiTimer *mt, time_t interval)
{
  TimerBinding *available = nullptr;
  for (auto &binding : timerBinding)
  {
    if (binding.mt == mt)
    {
      available = &binding;
      esp_timer_stop(binding.esp32Timer);
      break;
    }
    if (available == nullptr && binding.mt == nullptr)
    {
      available = &binding;
    }
  }
  if (available == nullptr)
  {
    return nullptr;
  }

  if (available->mt == nullptr)
  {
    esp_timer_create_args_t args = {};
    args.callback = timerHandler;
    args.arg = mt;
    args.name = "MultiTimer";
    if (esp_timer_create(&args, &available->esp32Timer) != ESP_OK)
    {
      return nullptr;
    }
    available->mt = mt;
  }
  mt->triggered = false;
  if (esp_timer_start_once(available->esp32Timer, static_cast<uint64_t>(interval) * 1000) != ESP_OK)
  {
    esp_timer_delete(available->esp32Timer);
    available->esp32Timer = nullptr;
    available->mt = nullptr;
    return nullptr;
  }
  return available->esp32Timer;
}

bool MultiTimer::dettach(const MultiTimer *mt)
{
  for (auto &binding : timerBinding)
  {
    if (binding.mt == mt)
    {
      esp_timer_stop(binding.esp32Timer);
      esp_timer_delete(binding.esp32Timer);
      binding.esp32Timer = nullptr;
      binding.mt = nullptr;
      return true;
    }
  }
  return false;
}
#else
bool MultiTimer::timerHandler(void *timerNo)
//****************************************************************************************
{
  uint32_t ix = reinterpret_cast<uint32_t>(timerNo);
  if ((ix >= MAX_ESP32_NUM_TIMERS) || (NULL == timerBinding[ix].mt))
  {
    return false;
  }

  timerBinding[ix].mt->triggered = true;
  return true;
}

ESP32Timer *MultiTimer::attach(MultiTimer *mt, time_t interval)
//****************************************************************************************
{
  for (int i = 0; i < MAX_ESP32_NUM_TIMERS; ++i)
  {
    if (mt == timerBinding[i].mt)
    {
      ESP32Timer *et = timerBinding[i].esp32Timer;
      et->detachInterrupt();
      timer_isr_callback_remove((timer_group_t)et->getTimerGroup(), (timer_idx_t)et->getTimer());
      et->attachInterruptInterval(interval * 1000, MultiTimer::timerHandler);
      return et;
    }
    else if (NULL == timerBinding[i].mt)
    {
      timerBinding[i].mt = mt;
      timerBinding[i].esp32Timer = new ESP32Timer(i);

      mt->triggered = false;
      timerBinding[i].esp32Timer->attachInterruptInterval(interval * (1000000L / (1 IN_SECONDS)), MultiTimer::timerHandler);
      return timerBinding[i].esp32Timer;
    }
  }

  return NULL;
}

bool MultiTimer::dettach(const MultiTimer *mt)
//****************************************************************************************
{
  for (int i = 0; i < MAX_ESP32_NUM_TIMERS; ++i)
  {
    if (mt == timerBinding[i].mt)
    {
      mt->logger->debug(LOGTAG, "Dettaching from %d", i);
      timerBinding[i].mt = NULL;

      ESP32Timer *et = timerBinding[i].esp32Timer;
      et->detachInterrupt();
      timer_isr_callback_remove((timer_group_t)et->getTimerGroup(), (timer_idx_t)et->getTimer());

      delete timerBinding[i].esp32Timer;
      timerBinding[i].esp32Timer = NULL;
    }

    return true;
  }

  return false;
}
#endif
