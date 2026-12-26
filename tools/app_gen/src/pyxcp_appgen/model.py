#!/usr/bin/env python
# -*- coding: utf-8 -*-


from dataclasses import dataclass, field


@dataclass(slots=True)
class XcpTimeouts:
    """XCP protocol timeout values (all in milliseconds).
    """

    t1: int
    """T1 [ms] Time-out of the standard CTO, for example CONNECT."""
    t2: int
    """T2 [ms] Time-out of the checksum calculation."""
    t3: int
    """T3 [ms] Time-out of NVM programming: PROGRAM_START, PROGRAM_VERIFY, PROGRAM_PREPARE."""
    t4: int
    """T4 [ms] Time-out of NVM programming: PROGRAM_CLEAR."""
    t5: int
    """T5 [ms] Time-out of NVM programming: PROGRAM, PROGRAM_RESET, PROGRAM_MAX."""
    t6: int
    """T6 [ms] Time-out of the command CONNECT(USER_DEFINED)."""
    t7: int
    """T7 [ms] Time-out of the pre-action."""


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
