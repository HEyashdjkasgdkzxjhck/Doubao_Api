#pragma once

class FDoubaoLocalConversationPause
{
public:
    bool Pause(bool bHasActiveOrAwaitingTurn)
    {
        if (bPaused)
        {
            return false;
        }
        bPaused = true;
        bWaitingForTurnCompletion = bHasActiveOrAwaitingTurn;
        return true;
    }

    bool Resume()
    {
        if (!bPaused)
        {
            return false;
        }
        bPaused = false;
        bWaitingForTurnCompletion = false;
        return true;
    }

    void CompleteTurn()
    {
        bWaitingForTurnCompletion = false;
    }

    void BeginUserSession()
    {
        Reset();
    }

    void BeginRecoverySession()
    {
        bWaitingForTurnCompletion = false;
    }

    void EndSession()
    {
        Reset();
    }

    void Reset()
    {
        bPaused = false;
        bWaitingForTurnCompletion = false;
    }

    bool IsPaused() const { return bPaused; }
    bool IsWaitingForTurnCompletion() const { return bWaitingForTurnCompletion; }
    bool BlocksNewInput() const { return bPaused; }

private:
    bool bPaused = false;
    bool bWaitingForTurnCompletion = false;
};
