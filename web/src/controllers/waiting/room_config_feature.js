import { registerClientFeature } from '../../client_features.js';
import { ServerType } from '../../protocol.js';
import { createRoomConfigClient } from '../shared/room_config_client.js';
import { createRoomConfigPanel } from '../shared/room_config_ui.js';

// Waiting supplies this feature; the server manifest owns visibility/access.
// Form fields still come from each selected controller's schema.
export function installWaitingRoomConfig({ manager, state, button, send, onOpen,
  registerMessageHandler, registerConnectionReset }) {
  const panel = createRoomConfigPanel({ manager, state,
    onOpen() { onOpen?.(); client.request(); },
    onApply: changes => client.apply(changes),
    onRefresh: () => client.request(),
  });
  const client = createRoomConfigClient({ send,
    onUpdate: ({ schema, state: configState, lastResult, ...sync }) => {
      panel.render(schema, configState, sync);
      if (lastResult) panel.setResult(lastResult);
    },
  });
  registerClientFeature('room_config', {
    button, title: 'ui.quick.roomConfig',
    toggle(force) { panel.toggle(force); return panel.isOpen(); },
  });
  registerConnectionReset(() => { client.reset(); panel.hide(); });
  registerMessageHandler(ServerType.RoomConfigSchema, msg => client.handle('schema', msg.data));
  registerMessageHandler(ServerType.RoomConfigState, msg => client.handle('state', msg.data));
  registerMessageHandler(ServerType.RoomConfigResult, msg => client.handle('result', msg.data));
  return { panel, client };
}
