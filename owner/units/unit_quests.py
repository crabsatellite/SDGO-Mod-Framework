"""Additive, one-time PvP completion quests. No player state is included."""
import struct


def encode(quest_id, objective, matches, category, name, goal, description, *, level=0):
    from .compiler import wchar
    if any(type(n) is not int for n in (quest_id, objective, matches, category, level)):
        raise ValueError("任务编号、条件和奖励必须使用整数")
    if not (0 < quest_id <= 9999999 and 0 < objective < 2**31 and 1 <= matches <= 65535
            and 1100000 <= category <= 1199999 and 0 <= level <= 255):
        raise ValueError("任务编号、条件或奖励超出范围")
    row = bytearray(1756)
    struct.pack_into("<IBB", row, 0, quest_id, 0, 1)
    struct.pack_into("<BBI", row, 112, 2, 1, objective)
    struct.pack_into("<IBBBIIB", row, 140, matches, 0, level, 1, category, 1, 7)
    for offset, length, value in [(10, 50, name), (156, 400, goal), (956, 400, description)]:
        if not isinstance(value, str) or not value.strip() or any(ord(c) < 32 for c in value):
            raise ValueError("任务文本须为非空单行文字")
        wchar(row, offset, length, value)
    return bytes(row)


def decode(row):
    if len(row) != 1756:
        raise ValueError("任务记录长度无效")
    def text(offset, length):
        return row[offset:offset + length*2].decode("utf-16-le").split(chr(0))[0]
    def number(offset):
        return struct.unpack_from("<I", row, offset)[0]
    data = dict(quest_id=number(0), objective=number(114), matches=number(140),
                category=number(147), level=row[145], name=text(10, 50),
                goal=text(156, 400), description=text(956, 400))
    if encode(**data) != row:
        raise ValueError("任务含未声明条件、奖励或保留字段")
    return data


def server_definition(row):
    data = decode(row)
    return {"QuestID": data["quest_id"], "Activation": 1, "Name": data["name"],
            "ServerLimit": 0, "ServerSelect": 0, "Type": 2, "MissionType": 1,
            "RankEvaluation": 0, "MissionID": data["objective"], "UnitMode": 0,
            **{f"UnitValue{i}": 0 for i in range(1, 6)}, "Group": 0,
            "NeedCount": data["matches"], "Repeat": 0, "NeedLevel": data["level"],
            "RewardType": 1, "Reward": data["category"], "RewardCount": 1}
