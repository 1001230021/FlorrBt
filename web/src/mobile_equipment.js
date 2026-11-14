// 触屏装备先选物品再选槽位；换场景、关闭背包或失去编辑权限会撤销选择。
export function createMobileEquipmentSelection({context,canEdit,hasItem,equip}) {
  let pending=null, owner=null;
  function reset() { pending=null; owner=null; }
  function current() {
    if(!canEdit() || owner!==context() || (pending && !hasItem(pending)))reset();
    return pending;
  }
  return {
    selectItem(item) {
      if(!canEdit() || !hasItem(item))return false;
      pending={petalType:item.petalType,rarity:item.rarity};owner=context();return true;
    },
    selectSlot(index) {
      const item=current();if(!item || !Number.isInteger(index) || index<0)return false;
      reset();equip(index,item);return true;
    },
    get pending() {return current();}, reset,
  };
}
