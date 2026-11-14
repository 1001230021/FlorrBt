// 命令编码器：把注册表中的命令映射到现有二进制包。
// 不改变任何字节；只提供统一的调用入口，便于后续接入客户端指令层。
import { CommandId } from './command_ids.js';
import {
  packChat,
  packInputFrame,
  packSkill,
  packTalentRequest,
} from './protocol.js';

// 编码失败返回 null（例如聊天超长），调用方照旧处理。
export function encodeCommand(id, args = {}) {
  switch (id) {
    case CommandId.inputFrame:
      return packInputFrame(
        args.sequence ?? 0,
        args.targetServerTick ?? 0,
        args.moveX ?? 0,
        args.moveY ?? 0,
        !!args.attacking,
        !!args.defending,
        !!args.digging,
      );
    case CommandId.chatSay:
      return packChat(args.flag ?? 0, args.message ?? '');
    case CommandId.skillUse:
      return packSkill(args.skillIndex ?? 0);
    case CommandId.talentAllocate:
      return packTalentRequest(args.action ?? 0, args.talents ?? []);
    default:
      return null;
  }
}
