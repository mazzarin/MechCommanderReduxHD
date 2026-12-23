#include "stdafx.h"
#include "save/MCSaveFields.h"
#include "ai/MCGlobalMap.h"
#include "ai/MCMovePath.h"
#include "ai/MCMovePathManager.h"
#include "ai/MCTacticalOrder.h"
#include "object/MCCommander.h"
#include "object/MCMechWarrior.h"
#include "object/MCMoverGroup.h"
#include "object/MCPilotAlarm.h"
#include "object/MCPilotOrders.h"
#include "object/MCPotentialContact.h"
#include "object/MCSensorSystem.h"
#include "object/MCTacOrderQueue.h"
#include "object/MCTeam.h"
#include "save/MCSaveFieldsParts.h"

// The pilots' fields, their orders and paths, the teams', groups' and sensors'.

auto MCSaveFields::Fields(MCSaveArchive& a, MCMechWarrior& o) -> void
{
    a.Class("MCMechWarrior");
    MC_REBUILT(Name, "the mission's own load reads it");
    MC_REBUILT(Callsign, "the mission's own load reads it");
    MC_REBUILT(Picture, "the mission's own load reads it");
    MC_REBUILT(VideoStr, "the mission's own load reads it");
    MC_REBUILT(AudioStr, "the mission's own load reads it");
    MC_REBUILT(BrainStr, "the mission's own load reads it");
    MC_SAVED(Index);
    MC_SAVED(PaintScheme);
    MC_SAVED_WITHIN(Rank, 0, MCSaveLimits::MostRank);
    MC_SAVED(Skills);
    MC_SAVED(Professionalism);
    MC_SAVED(Decorum);
    MC_SAVED(Aggressiveness);
    MC_SAVED(Courage);
    MC_SAVED(BaseCourage);
    MC_SAVED(Wounds);
    MC_SAVED(Status);
    MC_SAVED(EscapesThruEjection);
    MC_SAVED(LastUnderAttackTime);
    MC_SAVED(Weapons50Sent);
    MC_SAVED(WeaponsOutSent);
    MC_SAVED(LastContactTime);
    MC_SAVED(LastMessageType);
    MC_SAVED(LastMessage);
    MC_SAVED(LastMessageTime);
    MC_SAVED(NotMineYet);
    MC_SAVED(Team);
    MC_SAVED(Vehicle);
    MC_SAVED(Alignment);
    MC_SAVED(NumSkillUses);
    MC_SAVED(NumSkillSuccesses);
    MC_SAVED(NumKilled);
    MC_SAVED(NumRams);
    MC_SAVED(NumJumpAttacks);
    MC_SAVED(SkillRank);
    MC_SAVED(SkillPoints);
    MC_SAVED(OriginalSkills);
    MC_SAVED(LatestSkills);
    MC_SAVED(DescIndex);
    MC_SAVED(NameIndex);
    MC_SAVED(TimeOfLastOrders);
    MC_SAVED(Attackers);
    MC_SAVED(AttackRadius);
    MC_SAVED(Memory);
    MC_REBUILT(Brain, "the mission's own load makes it; what it remembers is the scripts'");
    MC_SAVED(BrainAlarmHandled);
    MC_SAVED(BrainUpdateTime);
    MC_SAVED(CombatUpdateTime);
    MC_SAVED(MovementUpdateTime);
    MC_SAVED(WeaponsStatus);
    MC_SAVED(WeaponsStatusResult);
    MC_SAVED(NewTacOrderReceived);
    MC_SAVED(TacOrder);
    MC_SAVED(LastTacOrder);
    MC_SAVED(CurTacOrder);
    MC_SAVED(Alarm);
    MC_SAVED(AlarmPriority);
    MC_SAVED(PlayerOrderFromQueue);
    MC_SAVED(TacOrderQueueExecuting);
    MC_SAVED(QueuedOrders);
    MC_SAVED(NextTacOrderId);
    MC_SAVED(LastTacOrderId);
    MC_NOT_NEEDED(RefusedTacOrderId, "only a match's next status update sends it");
    MC_NOT_NEEDED(UntoldTacOrderId, "only a match's next mover update tells of it");
    MC_SAVED(MoveOrders);
    MC_SAVED(AttackOrders);
    MC_SAVED(OrderFireRange);
    MC_SAVED(OrderFireOdds);
    MC_SAVED(LastTarget);
    MC_SAVED(LastTargetTime);
    MC_SAVED(LastTargetObliterate);
    MC_SAVED(LastTargetFriendly);
    MC_SAVED(LastTargetConserveAmmo);
    MC_SAVED(OrderState);
    MC_SAVED(MovePathRequest);
    MC_SAVED(DebugFlags);
    MC_REBUILT(Radio, "the pilot's radio is made with it");
    MC_SAVED(OldPilot);
    MC_SAVED(AmmoOutSent);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCAttackerRec& o) -> void
{
    a.Class("MCAttackerRec");
    MC_SAVED(AttackerId);
    MC_SAVED(LastTime);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCPilotAlarm& o) -> void
{
    a.Class("MCPilotAlarm");
    MC_SAVED_WITHIN(NumTriggers, 0, MCPilotAlarm::MaxTriggers);
    MC_SAVED(Trigger);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCTacticalOrder& o) -> void
{
    a.Class("MCTacticalOrder");
    MC_SAVED(Id);
    MC_SAVED(Time);
    MC_SAVED(DelayedTime);
    MC_SAVED(LastTime);
    MC_SAVED(UnitOrder);
    MC_SAVED(Origin);
    MC_SAVED(Code);
    MC_SAVED(MoveParams);
    MC_SAVED(AttackParams);
    MC_SAVED(Target);
    MC_SAVED(TargetObjectClass);
    MC_SAVED(SelectionIndex);
    MC_SAVED(Stage);
    MC_SAVED(PointLocalMoverId);
    MC_SAVED(GroupFlags);
    MC_SAVED(Data);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCQueuedTacOrder& o) -> void
{
    a.Class("MCQueuedTacOrder");
    MC_SAVED(Id);
    MC_SAVED(Point);
    MC_SAVED(PackedData);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCTacOrderQueue& o) -> void
{
    a.Class("MCTacOrderQueue");
    MC_SAVED(_Orders);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCMoveOrders& o) -> void
{
    a.Class("MCMoveOrders");
    MC_SAVED(Time);
    MC_SAVED(Origin);
    MC_SAVED(SpeedType);
    MC_SAVED(SpeedVelocity);
    MC_SAVED(SpeedState);
    MC_SAVED(SpeedThrottle);
    MC_SAVED(GoalType);
    MC_SAVED(GoalObject);
    MC_SAVED(GoalObjectPosition);
    MC_SAVED(GoalLocation);
    MC_SAVED(NextUpdate);
    MC_SAVED(ScriptGoal);
    MC_SAVED(WayPath);
    MC_SAVED(CurWayPt);
    MC_SAVED(CurWayDir);
    MC_SAVED(PathType);
    MC_SAVED(OriginalGlobalGoal);
    MC_SAVED(GlobalGoalLocation);
    MC_SAVED(GlobalPath);
    MC_SAVED_WITHIN(NumGlobalSteps, -1, MCGlobalMap::MaxPathSteps);
    MC_SAVED_WITHIN(CurGlobalStep, -1, MCGlobalMap::MaxPathSteps);
    MC_EXPECT("CurGlobalStep", o.CurGlobalStep == o.NumGlobalSteps || o.CurGlobalStep < MCGlobalMap::MaxPathSteps);
    MC_SAVED(Route);
    MC_SAVED(Spot);
    MC_SAVED(Path);
    MC_SAVED(TimeOfLastStep);
    MC_SAVED(MoveState);
    MC_SAVED(MoveStateGoal);
    MC_SAVED(MoveStateGoalChanged);
    MC_SAVED(YieldTime);
    MC_SAVED(YieldState);
    MC_SAVED(WaitForPointTime);
    MC_SAVED(Run);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCMovePath& o) -> void
{
    a.Class("MCMovePath");
    MC_SAVED(Goal);
    MC_SAVED(Target);
    MC_SAVED(StepList);
    // (A path's list is one longer than its steps, so the step past the last is there too.)
    MC_SAVED_WITHIN(NumSteps, 0, MCSaveLimits::LastOf(o.StepList));
    MC_SAVED_WITHIN(NumStepsWhenNotPaused, 0, MCSaveLimits::LastOf(o.StepList));
    // (With no steps left nothing is looked up by it: a jump ordered without a path still moves it on as it lands.)
    MC_SAVED_WITHIN(CurStep, 0,
                    o.NumSteps == 0 && o.NumStepsWhenNotPaused == 0 ? static_cast<int64_t>(MCSaveArchive::MostListed)
                                                                    : MCSaveLimits::LastOf(o.StepList));
    MC_SAVED(Cost);
    MC_NOT_NEEDED(Marked, "nothing marks a path");
    MC_SAVED_WITHIN(GlobalStep, -1, MCGlobalMap::MaxPathSteps - 1);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCPathStep& o) -> void
{
    a.Class("MCPathStep");
    MC_SAVED(TileR);
    MC_SAVED(TileC);
    MC_SAVED(CellR);
    MC_SAVED(CellC);
    MC_SAVED(DistanceToGoal);
    MC_SAVED(Destination);
    MC_SAVED(Direction);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCAttackOrders& o) -> void
{
    a.Class("MCAttackOrders");
    MC_SAVED(Time);
    MC_SAVED(Origin);
    MC_SAVED(Type);
    MC_SAVED(Target);
    MC_SAVED(TargetPoint);
    MC_SAVED(AimLocation);
    MC_SAVED(Pursue);
    MC_SAVED(TargetTime);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCPathQueueRec& o) -> void
{
    a.Class("MCPathQueueRec");
    MC_SAVED(Priority);
    MC_SAVED(Pilot);
    MC_SAVED(SelectionIndex);
    MC_SAVED(MoveParams);
    MC_SAVED(InitPath);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCTeam& o) -> void
{
    a.Class("MCTeam");
    MC_SAVED(Id);
    MC_SAVED(Alignment);
    MC_SAVED(Roster);
    MC_SAVED(FirstObjective);
    MC_SAVED(NumObjectives);
    MC_SAVED_WITHIN(SensorsPerUpdate, 0, MCTeam::MostSensorsPerUpdate);
    MC_SAVED(NextSensorUpdate);
    MC_SAVED(NumEnemyContacts);
    MC_SAVED(_Sensors);
    MC_SAVED(_LosContacts);
    MC_SAVED(_SensorContacts);
    MCSaveParts::Trackers(a, "_Ecms", o._Ecms, &MCMover::EcmTracker);
    MCSaveParts::Trackers(a, "_Jammers", o._Jammers, &MCMover::JammerTracker);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCCommander& o) -> void
{
    a.Class("MCCommander");
    MC_SAVED(Id);
    MC_SAVED(Team);
    MC_REBUILT(Groups, "the mission's own load makes them; each is saved by its commander and number");
    MC_SAVED(NumSmallStrikes);
    MC_SAVED(NumLargeStrikes);
    MC_SAVED(NumSensorStrikes);
    MC_SAVED(NumCameraDrones);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCMoverGroup& o) -> void
{
    a.Class("MCMoverGroup");
    MC_SAVED(Id);
    MC_SAVED(Movers);
    MC_SAVED(Point);
    MC_SAVED(DisbandOnNoPoint);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCSensorSystem& o) -> void
{
    a.Class("MCSensorSystem");
    MC_SAVED(Id);
    MC_SAVED(Owner);
    MC_SAVED(Team);
    MC_SAVED(TeamIndex);
    MC_SAVED(TeamSensorSlot);
    MC_SAVED(Range);
    MC_SAVED(SpeedRange);
    MC_SAVED(CurrentRange);
    MC_SAVED(RangeChangeTurn);
    MC_SAVED(TeamMultiplier);
    MC_SAVED(Multiplier);
    MC_SAVED(NextScanTime);
    MC_SAVED(LastScanTime);
    MC_SAVED(LastMultiplierTime);
    MC_SAVED(ScanFrequency);
    MC_SAVED(TotalContacts);
    MC_SAVED(_Contacts);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCSystemTracker& o) -> void
{
    a.Class("MCSystemTracker");
    MC_SAVED(Owner);
    MC_SAVED(MasterId);
    MC_SAVED(Effect);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCPotentialContact& o) -> void
{
    a.Class("MCPotentialContact");
    MC_SAVED(Id);
    MC_SAVED(Object);
    MC_SAVED(ContactType);
    MC_SAVED(Visibility);
    MC_SAVED(ContactStatus);
    MC_SAVED(NumSensors);
    MC_SAVED(LostVisual);
    MC_SAVED(TeamSlot);
    MC_SAVED(SensorSlots);
    MC_REBUILT(ListEntry, "the lists are filled in their saved order");
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCMemoryCell& o) -> void
{
    a.Class("MCMemoryCell");
    // An integer or a real, as the brain keeps it: its 32 bits either way.
    MC_SAVED(Integer);
    MC_SAVED_APART(Real, "the same 32 bits");
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCWayPath& o) -> void
{
    a.Class("MCWayPath");
    MC_SAVED(NumPoints);
    MC_SAVED(CurPoint);
    MC_SAVED(Points);
    MC_SAVED(Mode);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCTacOrderMoveParams& o) -> void
{
    a.Class("MCTacOrderMoveParams");
    MC_SAVED(WayPath);
    MC_SAVED(FaceObject);
    MC_SAVED(Wait);
    MC_SAVED(Mode);
    MC_SAVED(EscapeTile);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCTacOrderAttackParams& o) -> void
{
    a.Class("MCTacOrderAttackParams");
    MC_SAVED(Type);
    MC_SAVED(Method);
    MC_SAVED(Range);
    MC_SAVED(AimLocation);
    MC_SAVED(Pursue);
    MC_SAVED(Obliterate);
    MC_SAVED(TargetPoint);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCGlobalPathStep& o) -> void
{
    a.Class("MCGlobalPathStep");
    MC_SAVED(ThruArea);
    MC_SAVED(GoalDoor);
    MC_SAVED(GoalCell);
    MC_SAVED(CostToGoal);
}

auto MCSaveParts::Trackers(MCSaveArchive& a, std::string_view name,
                           std::list<std::shared_ptr<MCSystemTracker>>& trackers,
                           std::weak_ptr<MCSystemTracker> MCMover::* ofUnit) -> void
{
    if (a.Noting())
    {
        a.Unsaved(name, MCFieldMark::Saved, {});
        return;
    }

    size_t count = trackers.size();
    a.Count(name, count);

    if (a.Reading())
    {
        trackers.clear();

        for (size_t i = 0; i < count && !a.Error(); i++)
        {
            const std::shared_ptr<MCSystemTracker>& tracker =
                trackers.emplace_back(std::make_shared<MCSystemTracker>());
            a.Within(name, [&] { a.Value(std::to_string(i), *tracker); });

            // The unit's own, which takes it off the team as the unit goes.
            if (const auto unit = std::dynamic_pointer_cast<MCMover>(LockObject(tracker->Owner)))
            {
                (*unit).*ofUnit = tracker;
            }
        }

        return;
    }

    size_t index = 0;

    for (const std::shared_ptr<MCSystemTracker>& tracker : trackers)
    {
        a.Within(name, [&] { a.Value(std::to_string(index++), *tracker); });
    }
}
