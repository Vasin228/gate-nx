#pragma once
namespace gatenx::intro_profile {
#if __has_include("IntroBindings.private.inl")
#include "IntroBindings.private.inl"
inline constexpr bool Available=true;
#else
inline constexpr bool Available=false;
inline constexpr int LastRoom=100001;
inline constexpr int NetTarget=100002;
inline constexpr int NetAnchor=100003;
inline constexpr int NetTrigger=100004;
inline constexpr int EntryObject=100005;
inline constexpr int FirstGuard=100006;
inline constexpr int NextGuard=100007;
inline constexpr int EndGate=100008;
inline constexpr int EndButton=100009;
inline constexpr int Heater=100010;
inline constexpr int Booth=100011;
inline constexpr int PowerPart=100012;
inline constexpr int StoryGuard=100013;
inline constexpr int ApproachGuard=100014;
inline constexpr int GuardStage=100015;
inline constexpr int TrainingDummy=100016;
inline constexpr int PlayerStart=100017;
inline constexpr int EndOutlet=100018;
inline constexpr int EntryDoor=100019;
inline constexpr int Shack=100020;
inline constexpr int NetMarker=100021;
inline constexpr int NetGate=100022;
inline constexpr int NetBox=100023;
inline constexpr int StoryMarker=100024;
inline constexpr int PalItem=100025;
inline constexpr int HatItem=100026;
inline constexpr int LowerMarker=100027;
inline constexpr int VentEntry=100028;
inline constexpr int DoorStart=100029;
inline constexpr int DoorGroup=100030;
inline constexpr int DoorEnd=100031;
inline constexpr int CrateMeshShift=100032;
inline constexpr int DummyRoot=100033;
inline constexpr int DummyMesh=100034;
inline constexpr int DummyJoint=100035;
inline constexpr int RoomMarker=100036;
inline constexpr int HeaterMesh=100037;
inline constexpr int HeaterPart=100038;
inline constexpr int HeaterPlug=100039;
inline constexpr int NetPartA=100040;
inline constexpr int NetPartB=100041;
inline constexpr int OutletMesh=100042;
inline constexpr int VentMesh=100043;
inline constexpr int EntranceMesh=100044;
inline constexpr int SwingMeshA=100045;
inline constexpr int SwingMeshB=100046;
inline constexpr int SwingMeshC=100047;
inline constexpr int SwingMeshD=100048;
inline constexpr int FirstCrate=100049;
inline constexpr int TargetCrate=100050;
inline constexpr int LastCrate=100051;
inline constexpr int Cage=100052;
inline constexpr int FinalExport=100053;
inline constexpr int MovingPart=100054;
inline constexpr int PalMesh=100055,HatMesh=100056;
inline constexpr double HeaterZBias=0.;
#endif
}
