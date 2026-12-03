/** Shapes returned by the Symfony API (see server/src/Repository/OrderRepository.php). */

export interface OrderItem {
  sku?: string | null;
  name?: string | null;
  qty?: number | null;
}

export interface Order {
  id: number;
  externalId: string;
  status: 'NEW' | 'RELEASED' | (string & {});
  items: OrderItem[];
  createdAt: string;
  updatedAt: string;
}

export interface OrdersResponse {
  orders: Order[];
}

export interface ImportResponse {
  created: string[];
  existing: string[];
  orders: Order[];
}
