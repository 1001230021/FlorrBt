import { rarityColor, rarityName } from "./protocol.js";
import { createVirtualRows } from "./virtual_rows.js";

// 分组和物品按身份复用；数量变化只更新角标，保留焦点、拖动捕获和现有图片。
export function createInventoryView({ groupInventoryItems, makePetalStack, effectivePetalCardCopy,
  getPetalDisplayName, formatPetalItem, formatCount = String, attachPetalInfoTooltip,
  beginDrag, shouldSuppressClick, equipFromInventory, isOpen = () => true,
  virtualRowsOptions = {} }) {
  const containers = new WeakMap();
  const variantsOf = item => Array.isArray(item?.typeStack) && item.typeStack.length ? item.typeStack : [item];

  function makeStack(variants) {
    if (variants.length === 1) {
      const item = variants[0];
      return makePetalStack(item.petalType, item.rarity, item.count);
    }
    const stack = document.createElement("span");
    stack.className = "inventory-type-stack";
    for (let depth = Math.min(variants.length, 3) - 1; depth >= 0; depth--) {
      const item = variants[depth], layer = makePetalStack(item.petalType, item.rarity, depth ? 0 : item.count);
      layer.classList.add("inventory-type-stack-layer");
      layer.style.setProperty("--type-stack-depth", String(depth));
      stack.appendChild(layer);
    }
    return stack;
  }

  function updateCard(record, item, prepare = true) {
    record.item = item;
    const variants = variantsOf(item), visible = variants.slice(0, 3);
    const key = visible.map(v => [v.petalType, v.rarity, effectivePetalCardCopy(v.petalType, v.rarity), getPetalDisplayName(v.petalType)].join(":")).join("|");
    record.button.classList.toggle("type-stacked", variants.length > 1);
    if (record.visualKey !== key) {
      if (!prepare) return false;
      record.visualKey = key;
      const stack = makeStack(variants);
      record.front = variants.length > 1 ? stack.lastElementChild : stack;
      record.button.replaceChildren(stack);
      attachPetalInfoTooltip(record.button, item.petalType, item.rarity);
      record.badge = record.front.querySelector(".petal-count");
    }
    const count = variants[0].count || 0;
    if (count > 1 && !record.badge) {
      record.badge = document.createElement("span");
      record.badge.className = "petal-count";
      record.front.appendChild(record.badge);
    }
    if (record.badge) {
      record.badge.hidden = count <= 1;
      const text = "x" + formatCount(count);
      if (record.badge.textContent !== text) record.badge.textContent = text;
    }
    const title = variants.map(v => formatPetalItem(v.petalType, v.rarity, v.count)).join("\n");
    if (record.button.title !== title) record.button.title = title;
    return true;
  }

  function render(container, items) {
    let view = containers.get(container);
    if (!view) {
      view = createVirtualRows({ ...virtualRowsOptions, root: container,
        isOpen: () => isOpen(container), itemClass: "inventory-item",
        keyOf: (item, group) => group.showHeader ? item.petalType + ":" + item.rarity : String(item.petalType),
        createGroup(group) {
          const section = document.createElement("section"), grid = document.createElement("div");
          section.className = "inventory-group"; section.dataset.groupKey = group.key; grid.className = "inventory-grid";
          let header = null;
          if (group.showHeader) {
            header = document.createElement("div"); header.className = "inventory-group-title"; section.appendChild(header);
          }
          section.appendChild(grid);
          return { element: section, grid, header };
        },
        updateGroup(record, group) {
          if (!record.header) return;
          const name = rarityName(group.rarity);
          if (record.header.textContent !== name) record.header.textContent = name;
          record.header.style.color = rarityColor(group.rarity, 1);
        },
        createItem(item) {
          const button = document.createElement("button"); button.type = "button"; button.className = "inventory-item";
          const card = { element: button, button, item, visualKey: null, front: null, badge: null };
          button.addEventListener("pointerdown", event => {
            if (card.item) beginDrag(event, button, "inventory", -1, card.item);
          });
          button.addEventListener("click", () => { if (card.item && !shouldSuppressClick()) equipFromInventory(card.item); });
          return card;
        },
        updateItem: updateCard,
      });
      containers.set(container, view);
    }
    const groups = groupInventoryItems(items);
    container.classList.toggle("hidden", groups.length === 0);
    view.render(groups.map(group => ({ ...group, key: group.showHeader ? "rarity:" + group.rarity : "stacked" })));
  }

  return { render,
    setVisible(container, visible) { containers.get(container)?.setVisible(visible); },
    refresh(container) { containers.get(container)?.refresh(); },
    dispose(container) { containers.get(container)?.dispose(); containers.delete(container); },
  };
}
