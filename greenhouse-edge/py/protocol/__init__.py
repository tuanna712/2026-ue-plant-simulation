"""Message schema shared by the edge app and the Unreal SimBridge plugin.

This package is the contract between sim and edge: SimBridge mirrors it in C++.
"""

from protocol.codec import SCHEMA_VERSION, decode, encode
from protocol.geometry import Box, Intrinsics, Pose
from protocol.transport import EdgeLink, SimLink
from protocol.messages import (
    EDGE_TO_SIM,
    MESSAGE_TYPES,
    SIM_TO_EDGE,
    AckMsg,
    CommandMsg,
    CommandResultMsg,
    DayStateMsg,
    Detection,
    DetectionsMsg,
    FrameMsg,
    GroundTruthMsg,
    LesionGT,
    LesionStage,
    LesionState,
    Message,
    ProtocolError,
)

__all__ = [
    "SCHEMA_VERSION",
    "EDGE_TO_SIM",
    "MESSAGE_TYPES",
    "SIM_TO_EDGE",
    "AckMsg",
    "Box",
    "CommandMsg",
    "CommandResultMsg",
    "DayStateMsg",
    "Detection",
    "DetectionsMsg",
    "EdgeLink",
    "FrameMsg",
    "GroundTruthMsg",
    "Intrinsics",
    "LesionGT",
    "LesionStage",
    "LesionState",
    "Message",
    "Pose",
    "ProtocolError",
    "SimLink",
    "decode",
    "encode",
]
