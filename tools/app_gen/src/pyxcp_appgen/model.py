#!/usr/bin/env python
# -*- coding: utf-8 -*-


from dataclasses import dataclass, field
from enum import IntEnum


class TimestampUnit(IntEnum):
    DAQ_TIMESTAMP_UNIT_1NS = 0b0000
    DAQ_TIMESTAMP_UNIT_10NS = 0b0001
    DAQ_TIMESTAMP_UNIT_100NS = 0b0010
    DAQ_TIMESTAMP_UNIT_1US = 0b0011
    DAQ_TIMESTAMP_UNIT_10US = 0b0100
    DAQ_TIMESTAMP_UNIT_100US = 0b0101
    DAQ_TIMESTAMP_UNIT_1MS = 0b0110
    DAQ_TIMESTAMP_UNIT_10MS = 0b0111
    DAQ_TIMESTAMP_UNIT_100MS = 0b1000
    DAQ_TIMESTAMP_UNIT_1S = 0b1001
    DAQ_TIMESTAMP_UNIT_1PS = 0b1010
    DAQ_TIMESTAMP_UNIT_10PS = 0b1011
    DAQ_TIMESTAMP_UNIT_100PS = 0b1100


@dataclass(slots=True)
class XcpTimeouts:
    """XCP protocol timeout values (all in milliseconds).
    """

    t1: int
    """T1 [ms] Time-out of the standard CTO, for example CONNECT."""
    t2: int
    """T2 [ms] Time-out of the checksum calculation."""
    t3: int
    """T3 [ms] Time-out of NVM programming: PROGRAM_START, PROGRAM_VERIFY,
    PROGRAM_PREPARE."""
    t4: int
    """T4 [ms] Time-out of NVM programming: PROGRAM_CLEAR."""
    t5: int
    """T5 [ms] Time-out of NVM programming: PROGRAM, PROGRAM_RESET, PROGRAM_MAX."""
    t6: int
    """T6 [ms] Time-out of the command CONNECT(USER_DEFINED)."""
    t7: int
    """T7 [ms] Time-out of the pre-action."""

    def as_dict(self) -> dict[str, int]:
        return {
            "t1": self.t1,
            "t2": self.t2,
            "t3": self.t3,
            "t4": self.t4,
            "t5": self.t5,
            "t6": self.t6,
            "t7": self.t7,
        }


@dataclass(slots=True)
class ProtocolSpecific:
    version: int
    """XCP protocol version."""
    timeouts: XcpTimeouts
    """XCP protocol timeout values."""
    max_cto: int
    """Maximum CTO (Command Transfer Object) size."""
    max_dto: int
    """Maximum DTO (Data Transfer Object) size."""


TIMEOUT_DEFAULTS = XcpTimeouts(3000, 10000, 10000, 5000, 5000, 5000, 3000)
VERSION_DEFAULT = 0x0104
MAX_CTO_DEFAULT = 64
MAX_DTO_DEFAULT = 64

PROTOCOL_DEFAULT = ProtocolSpecific(
    version=VERSION_DEFAULT,
    timeouts=TIMEOUT_DEFAULTS,
    max_cto=MAX_CTO_DEFAULT,
    max_dto=MAX_DTO_DEFAULT,
)
